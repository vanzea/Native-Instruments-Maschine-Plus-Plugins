// The math functions of the C library as WebAssembly, so that rondzing_reference.js can make the page
// use exactly the same ones as a C++ program linked with musl. Build line: see rondzing_reference.js.
#include <cmath>
#define F(n) extern "C" __attribute__ ((export_name ("m_" #n))) double m_##n (double x) { return std::n (x); }
F(sin) F(cos) F(tan) F(exp) F(tanh)
extern "C" __attribute__ ((export_name ("m_pow"))) double m_pow (double a, double b) { return std::pow (a, b); }
