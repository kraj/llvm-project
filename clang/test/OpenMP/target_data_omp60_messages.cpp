// RUN: %clang_cc1 -verify=omp60 -fopenmp -fopenmp-version=60 -std=c++20 -Wno-vla-cxx-extension -ferror-limit 100 %s
// RUN: %clang_cc1 -verify=omp60 -fopenmp-simd -fopenmp-version=60 -std=c++20 -Wno-vla-cxx-extension -ferror-limit 100 %s
// RUN: %clang_cc1 -verify=omp52 -fopenmp -fopenmp-version=52 -std=c++20 -Wno-vla-cxx-extension -ferror-limit 100 %s

// From OpenMP 6.0, the block of a 'target data' runs in a task, so the
// 'default' clause and the data-sharing rules of a task apply to it.

void foo(int);
void foo(int *);

int g;
namespace N {
int h;
}

// default(none): each variable used in the block needs an explicit
// data-sharing attribute.
void default_none(int *p, int x) {
  // omp52-error@+2 {{unexpected OpenMP clause 'default' in directive '#pragma omp target data'}}
  // omp60-note@+1 {{explicit data sharing attribute requested here}}
#pragma omp target data map(tofrom : p[0:1]) default(none)
  foo(x); // omp60-error {{variable 'x' must have explicitly specified data sharing attributes}}
  // A use_device_ptr item has one.
  // omp52-error@+1 {{unexpected OpenMP clause 'default' in directive '#pragma omp target data'}}
#pragma omp target data map(tofrom : p[0:1]) use_device_ptr(p) default(none)
  foo(p);
  // A variable declared in the block needs none.
  // omp52-error@+1 {{unexpected OpenMP clause 'default' in directive '#pragma omp target data'}}
#pragma omp target data map(tofrom : p[0:1]) default(none)
  {
    int y = 0;
    foo(y);
  }
}

template <typename T> void default_none_tmpl(T *p, T x) {
  // omp52-error@+2 {{unexpected OpenMP clause 'default' in directive '#pragma omp target data'}}
  // omp60-note@+1 {{explicit data sharing attribute requested here}}
#pragma omp target data map(tofrom : p[0:1]) default(none)
  foo(x); // omp60-error {{variable 'x' must have explicitly specified data sharing attributes}}
}

void default_none_inst(int *p) {
  default_none_tmpl(p, 1); // omp60-note {{in instantiation of function template specialization 'default_none_tmpl<int>' requested here}}
}

// default(private) and default(firstprivate): a local variable is fine. A
// namespace-scope variable needs an explicit attribute, and a variable-length
// array can't be made private or firstprivate.
void default_private(int *p, int x, int n) {
  // omp52-error@+1 {{unexpected OpenMP clause 'default' in directive '#pragma omp target data'}}
#pragma omp target data map(tofrom : p[0:1]) default(private)
  foo(x);
  // omp52-error@+2 {{unexpected OpenMP clause 'default' in directive '#pragma omp target data'}}
  // omp60-note@+1 2 {{explicit data sharing attribute requested here}}
#pragma omp target data map(tofrom : p[0:1]) default(private)
  foo(g + N::h); // omp60-error {{variable 'g' must have explicitly specified data sharing attributes}} omp60-error {{variable 'h' must have explicitly specified data sharing attributes}}
  int v[n]; // omp60-note {{'v' defined here}}
  // omp52-error@+1 {{unexpected OpenMP clause 'default' in directive '#pragma omp target data'}}
#pragma omp target data map(tofrom : p[0:1]) default(private)
  foo(v); // omp60-error {{arguments of OpenMP clause 'private' in '#pragma omp target_data' directive cannot be of variably-modified type 'int[n]'}}
}

void default_firstprivate(int *p, int x, int n) {
  // omp52-error@+1 {{unexpected OpenMP clause 'default' in directive '#pragma omp target data'}}
#pragma omp target data map(tofrom : p[0:1]) default(firstprivate)
  foo(x);
  // omp52-error@+2 {{unexpected OpenMP clause 'default' in directive '#pragma omp target data'}}
  // omp60-note@+1 2 {{explicit data sharing attribute requested here}}
#pragma omp target data map(tofrom : p[0:1]) default(firstprivate)
  foo(g + N::h); // omp60-error {{variable 'g' must have explicitly specified data sharing attributes}} omp60-error {{variable 'h' must have explicitly specified data sharing attributes}}
  int v[n]; // omp60-note {{'v' defined here}}
  // omp52-error@+2 {{unexpected OpenMP clause 'default' in directive '#pragma omp target data'}}
  // omp60-error@+1 {{arguments of OpenMP clause 'firstprivate' in '#pragma omp target_data' directive cannot be of variably-modified type 'int[n]'}}
#pragma omp target data map(tofrom : p[0:1]) default(firstprivate)
  foo(v);
}

// A structured binding is checked like any other variable.
struct S {
  int a, b;
};

void binding(int *p) {
  auto [a, b] = S{1, 2};
  // omp52-error@+2 {{unexpected OpenMP clause 'default' in directive '#pragma omp target data'}}
  // omp60-note@+1 {{explicit data sharing attribute requested here}}
#pragma omp target data map(tofrom : p[0:1]) default(none)
  foo(a); // omp60-error {{variable 'a' must have explicitly specified data sharing attributes}}
  // omp52-error@+1 {{unexpected OpenMP clause 'default' in directive '#pragma omp target data'}}
#pragma omp target data map(tofrom : p[0:1]) default(private)
  foo(b);
}

// The nesting rules of a task region apply to constructs closely nested in
// the block.
void nesting(int *p, int n) {
#pragma omp parallel
  {
#pragma omp target data map(tofrom : p[0:n])
    // omp60-error@+1 {{region cannot be closely nested inside 'target_data' region; perhaps you forget to enclose 'omp for' directive into a parallel region?}}
#pragma omp for
    for (int i = 0; i < n; ++i)
      foo(p[i]);
#pragma omp target data map(tofrom : p[0:n])
    // omp60-error@+1 {{region cannot be closely nested inside 'target_data' region; perhaps you forget to enclose 'omp single' directive into a parallel region?}}
#pragma omp single
    foo(0);
#pragma omp target data map(tofrom : p[0:n])
    {
      // omp60-error@+1 {{region cannot be closely nested inside 'target_data' region}}
#pragma omp barrier
    }
#pragma omp target data map(tofrom : p[0:n])
    // omp60-error@+1 {{region cannot be closely nested inside 'target_data' region}}
#pragma omp scope
    foo(1);
#pragma omp target data map(tofrom : p[0:n])
    // omp60-error@+1 {{region cannot be closely nested inside 'target_data' region}}
#pragma omp masked
    foo(2);
#pragma omp target data map(tofrom : p[0:n])
    // omp60-error@+1 {{region cannot be closely nested inside 'target_data' region}}
#pragma omp master
    foo(3);
  }
}

// The same constructs in a parallel region inside the block are fine.
void nesting_in_parallel(int *p, int n) {
#pragma omp target data map(tofrom : p[0:n])
#pragma omp parallel
  {
#pragma omp for
    for (int i = 0; i < n; ++i)
      foo(p[i]);
#pragma omp single
    foo(0);
#pragma omp barrier
#pragma omp scope
    foo(1);
#pragma omp masked
    foo(2);
#pragma omp master
    foo(3);
  }
}

// A reduction variable of the enclosing parallel region can't be used in the
// block.
void reduction(int *p) {
  int s = 0;
  // omp60-note@+1 {{defined as reduction}}
#pragma omp parallel reduction(+ : s)
#pragma omp target data map(tofrom : p[0:1])
  s += p[0]; // omp60-error {{reduction variables may not be accessed in an explicit task}}
  // omp60-note@+1 {{defined as reduction}}
#pragma omp parallel reduction(+ : s)
  // omp52-error@+1 {{unexpected OpenMP clause 'default' in directive '#pragma omp target data'}}
#pragma omp target data map(tofrom : p[0:1]) default(firstprivate)
  foo(s); // omp60-error {{reduction variables may not be accessed in an explicit task}}
}
