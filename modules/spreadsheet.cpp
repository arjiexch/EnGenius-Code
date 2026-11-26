#include "spreadsheet.hpp"   // Declares runSpreadsheetModule()
#include <algorithm> // Provides transform for case-insensitive search
#include <cctype>    // Provides tolower
#include <cmath>     // Provides sin, cos, log, exp, pow, sqrt, isfinite
#include <filesystem>// Provides filesystem directory creation
#include <fstream>   // Provides ofstream for CSV export
#include <iomanip>   // Provides setw, left, fixed, setprecision
#include <iostream>  // Provides cin and cout
#include <limits>    // Provides numeric_limits
#include <sstream>   // Provides ostringstream
#include <string>    // Provides string helpers
#include <utility>   // Provides pair
#include <vector>    // Provides vector for the formula library

using namespace std; // Brings std names into sheet.cpp
namespace fs = filesystem; // Short alias for std::filesystem

// ============================================================================
//  ENGINEERING FORMULA SHEET
//  A table-driven library of essential engineering formulas. Every formula is
//  one entry: name, written expression, inputs, output, and a calculation.
//  To add a formula, add ONE line to the matching category in buildLibrary().
//  (All text is plain ASCII so every Windows/Linux console shows it correctly.)
// ============================================================================

namespace { // Private formula-sheet helpers

// ---- Constants ----
constexpr double PI        = 3.14159265358979323846;
constexpr double G_ACC     = 9.80665;          // m/s^2   standard gravity
constexpr double G_GRAV    = 6.67430e-11;      // N*m^2/kg^2
constexpr double C_LIGHT   = 299792458.0;      // m/s
constexpr double H_PLANCK  = 6.62607015e-34;   // J*s
constexpr double R_GAS     = 8.314462618;      // J/(mol*K)
constexpr double Q_E       = 1.602176634e-19;  // C
constexpr double EPS0      = 8.8541878128e-12; // F/m
constexpr double MU0       = 1.25663706212e-6; // H/m
constexpr double K_COUL    = 8.9875517923e9;   // N*m^2/C^2
constexpr double SIGMA_SB  = 5.670374419e-8;   // W/(m^2*K^4)
constexpr double FARADAY   = 96485.33212;      // C/mol
constexpr double P_ATM     = 101325.0;         // Pa

#define D2R(x) ((x) * PI / 180.0)
#define R2D(x) ((x) * 180.0 / PI)
#define FN(...) [](const double* v) -> double { return (__VA_ARGS__); }
#define VR(sym, desc) {sym, desc}

inline double sq(double x) { return x * x; }

// Heron's formula for triangle area
double heron(double a, double b, double c) {
    double s = (a + b + c) / 2.0;
    return sqrt(s * (s - a) * (s - b) * (s - c));
}

// Combinations nCr
double nCr(double n, double r) {
    if (n < 0 || r < 0 || r > n || n != floor(n) || r != floor(r)) return NAN;
    if (r > n - r) r = n - r;
    double res = 1.0;
    for (int i = 1; i <= static_cast<int>(r); ++i) res = res * (n - r + i) / i;
    return res;
}

// Permutations nPr
double nPr(double n, double r) {
    if (n < 0 || r < 0 || r > n || n != floor(n) || r != floor(r)) return NAN;
    double res = 1.0;
    for (int i = 0; i < static_cast<int>(r); ++i) res *= (n - i);
    return res;
}

// (1 + rate%)^n used by the engineering-economics formulas
double pw(double ratePct, double n) { return pow(1.0 + ratePct / 100.0, n); }

// ---- Data structures ----
struct Var { const char* sym; const char* desc; };           // one input
typedef double (*CalcFn)(const double*);                      // calculation
struct Formula {
    const char* name;      // short title
    const char* expr;      // written formula
    vector<Var> in;        // inputs, in the order the calculation expects
    const char* out;       // output symbol
    const char* outUnit;   // output unit ("" if none)
    CalcFn fn;             // nullptr = reference-only formula
};
struct Category { const char* name; vector<Formula> items; };

// ============================================================================
//  THE FORMULA LIBRARY
// ============================================================================
vector<Category> buildLibrary() {
    vector<Category> L;

    // ------------------------------------------------------------------ 1
    L.push_back({"Algebra & Trigonometry", {
        {"Quadratic root x1", "x1 = (-b + sqrt(b^2 - 4ac)) / (2a)", {VR("a","coefficient a"),VR("b","coefficient b"),VR("c","coefficient c")}, "x1", "", FN((-v[1] + sqrt(v[1]*v[1] - 4*v[0]*v[2])) / (2*v[0]))},
        {"Quadratic root x2", "x2 = (-b - sqrt(b^2 - 4ac)) / (2a)", {VR("a","coefficient a"),VR("b","coefficient b"),VR("c","coefficient c")}, "x2", "", FN((-v[1] - sqrt(v[1]*v[1] - 4*v[0]*v[2])) / (2*v[0]))},
        {"Discriminant", "D = b^2 - 4ac", {VR("a","coefficient a"),VR("b","coefficient b"),VR("c","coefficient c")}, "D", "", FN(v[1]*v[1] - 4*v[0]*v[2])},
        {"Slope of a line", "m = (y2 - y1) / (x2 - x1)", {VR("x1","x of point 1"),VR("y1","y of point 1"),VR("x2","x of point 2"),VR("y2","y of point 2")}, "m", "", FN((v[3]-v[1]) / (v[2]-v[0]))},
        {"Distance between two points", "d = sqrt((x2-x1)^2 + (y2-y1)^2)", {VR("x1","x of point 1"),VR("y1","y of point 1"),VR("x2","x of point 2"),VR("y2","y of point 2")}, "d", "", FN(sqrt(sq(v[2]-v[0]) + sq(v[3]-v[1])))},
        {"Pythagorean theorem (hypotenuse)", "c = sqrt(a^2 + b^2)", {VR("a","leg a"),VR("b","leg b")}, "c", "", FN(sqrt(sq(v[0]) + sq(v[1])))},
        {"Pythagorean theorem (leg)", "a = sqrt(c^2 - b^2)", {VR("c","hypotenuse c"),VR("b","leg b")}, "a", "", FN(sqrt(sq(v[0]) - sq(v[1])))},
        {"Law of cosines", "c = sqrt(a^2 + b^2 - 2ab cos(C))", {VR("a","side a"),VR("b","side b"),VR("C","angle C (deg)")}, "c", "", FN(sqrt(sq(v[0]) + sq(v[1]) - 2*v[0]*v[1]*cos(D2R(v[2]))))},
        {"Law of sines (find side a)", "a = b sin(A) / sin(B)", {VR("b","side b"),VR("A","angle A (deg)"),VR("B","angle B (deg)")}, "a", "", FN(v[0]*sin(D2R(v[1])) / sin(D2R(v[2])))},
        {"Sum of first n integers", "S = n(n + 1) / 2", {VR("n","number of terms")}, "S", "", FN(v[0]*(v[0]+1)/2)},
        {"Sum of first n squares", "S = n(n + 1)(2n + 1) / 6", {VR("n","number of terms")}, "S", "", FN(v[0]*(v[0]+1)*(2*v[0]+1)/6)},
        {"Arithmetic series sum", "S = n/2 (2 a1 + (n - 1) d)", {VR("n","number of terms"),VR("a1","first term"),VR("d","common difference")}, "S", "", FN(v[0]/2*(2*v[1] + (v[0]-1)*v[2]))},
        {"Geometric series sum", "S = a1 (1 - r^n) / (1 - r)", {VR("a1","first term"),VR("r","common ratio"),VR("n","number of terms")}, "S", "", FN(v[0]*(1 - pow(v[1], v[2])) / (1 - v[1]))},
        {"Infinite geometric series", "S = a1 / (1 - r),  |r| < 1", {VR("a1","first term"),VR("r","common ratio")}, "S", "", FN(fabs(v[1]) < 1 ? v[0]/(1 - v[1]) : NAN)},
        {"Logarithm change of base", "log_b(x) = ln(x) / ln(b)", {VR("x","argument x"),VR("b","base b")}, "log_b(x)", "", FN(log(v[0]) / log(v[1]))},
        {"Degrees to radians", "rad = deg x pi / 180", {VR("deg","angle (deg)")}, "angle", "rad", FN(D2R(v[0]))},
        {"Radians to degrees", "deg = rad x 180 / pi", {VR("rad","angle (rad)")}, "angle", "deg", FN(R2D(v[0]))},
        {"Pythagorean identity (ref)", "sin^2(x) + cos^2(x) = 1;  1 + tan^2(x) = sec^2(x)", {}, "", "", nullptr},
        {"Double-angle identities (ref)", "sin(2x) = 2 sin x cos x;  cos(2x) = cos^2 x - sin^2 x", {}, "", "", nullptr},
        {"Angle-sum identities (ref)", "sin(A+B) = sinA cosB + cosA sinB;  cos(A+B) = cosA cosB - sinA sinB", {}, "", "", nullptr},
        {"Euler's formula (ref)", "e^(j x) = cos(x) + j sin(x)", {}, "", "", nullptr}
    }});

    // ------------------------------------------------------------------ 2
    L.push_back({"Geometry (Areas & Volumes)", {
        {"Area of a circle", "A = pi r^2", {VR("r","radius")}, "A", "", FN(PI*sq(v[0]))},
        {"Circumference of a circle", "C = 2 pi r", {VR("r","radius")}, "C", "", FN(2*PI*v[0])},
        {"Area of a rectangle", "A = l w", {VR("l","length"),VR("w","width")}, "A", "", FN(v[0]*v[1])},
        {"Perimeter of a rectangle", "P = 2 (l + w)", {VR("l","length"),VR("w","width")}, "P", "", FN(2*(v[0]+v[1]))},
        {"Area of a triangle", "A = 1/2 b h", {VR("b","base"),VR("h","height")}, "A", "", FN(0.5*v[0]*v[1])},
        {"Area of a triangle (Heron)", "A = sqrt(s(s-a)(s-b)(s-c)), s = (a+b+c)/2", {VR("a","side a"),VR("b","side b"),VR("c","side c")}, "A", "", FN(heron(v[0],v[1],v[2]))},
        {"Area of a trapezoid", "A = 1/2 (a + b) h", {VR("a","parallel side a"),VR("b","parallel side b"),VR("h","height")}, "A", "", FN(0.5*(v[0]+v[1])*v[2])},
        {"Area of an ellipse", "A = pi a b", {VR("a","semi-major axis"),VR("b","semi-minor axis")}, "A", "", FN(PI*v[0]*v[1])},
        {"Area of a circular sector", "A = 1/2 r^2 theta", {VR("r","radius"),VR("theta","angle (rad)")}, "A", "", FN(0.5*sq(v[0])*v[1])},
        {"Arc length", "s = r theta", {VR("r","radius"),VR("theta","angle (rad)")}, "s", "", FN(v[0]*v[1])},
        {"Area of a regular polygon", "A = n s^2 / (4 tan(pi/n))", {VR("n","number of sides"),VR("s","side length")}, "A", "", FN(v[0]*sq(v[1]) / (4*tan(PI/v[0])))},
        {"Volume of a box", "V = l w h", {VR("l","length"),VR("w","width"),VR("h","height")}, "V", "", FN(v[0]*v[1]*v[2])},
        {"Volume of a cube", "V = a^3", {VR("a","edge length")}, "V", "", FN(pow(v[0],3))},
        {"Volume of a cylinder", "V = pi r^2 h", {VR("r","radius"),VR("h","height")}, "V", "", FN(PI*sq(v[0])*v[1])},
        {"Surface area of a cylinder", "A = 2 pi r (r + h)", {VR("r","radius"),VR("h","height")}, "A", "", FN(2*PI*v[0]*(v[0]+v[1]))},
        {"Volume of a hollow cylinder (pipe)", "V = pi h (R^2 - r^2)", {VR("R","outer radius"),VR("r","inner radius"),VR("h","length")}, "V", "", FN(PI*v[2]*(sq(v[0])-sq(v[1])))},
        {"Volume of a cone", "V = 1/3 pi r^2 h", {VR("r","radius"),VR("h","height")}, "V", "", FN(PI*sq(v[0])*v[1]/3)},
        {"Lateral area of a cone", "A = pi r sqrt(r^2 + h^2)", {VR("r","radius"),VR("h","height")}, "A", "", FN(PI*v[0]*sqrt(sq(v[0])+sq(v[1])))},
        {"Volume of a sphere", "V = 4/3 pi r^3", {VR("r","radius")}, "V", "", FN(4.0/3.0*PI*pow(v[0],3))},
        {"Surface area of a sphere", "A = 4 pi r^2", {VR("r","radius")}, "A", "", FN(4*PI*sq(v[0]))},
        {"Volume of a pyramid", "V = 1/3 B h", {VR("B","base area"),VR("h","height")}, "V", "", FN(v[0]*v[1]/3)},
        {"Volume of a torus", "V = 2 pi^2 R r^2", {VR("R","major radius"),VR("r","minor radius")}, "V", "", FN(2*sq(PI)*v[0]*sq(v[1]))}
    }});

    // ------------------------------------------------------------------ 3
    L.push_back({"Calculus, Series & Transforms (Reference)", {
        {"Power rule", "d/dx [x^n] = n x^(n-1)", {}, "", "", nullptr},
        {"Product rule", "d/dx [u v] = u' v + u v'", {}, "", "", nullptr},
        {"Quotient rule", "d/dx [u / v] = (u' v - u v') / v^2", {}, "", "", nullptr},
        {"Chain rule", "d/dx [f(g(x))] = f'(g(x)) g'(x)", {}, "", "", nullptr},
        {"Derivatives of trig functions", "(sin x)' = cos x;  (cos x)' = -sin x;  (tan x)' = sec^2 x", {}, "", "", nullptr},
        {"Derivatives of exp and ln", "(e^x)' = e^x;  (ln x)' = 1/x;  (a^x)' = a^x ln a", {}, "", "", nullptr},
        {"Integral power rule", "int x^n dx = x^(n+1) / (n+1) + C,  n != -1", {}, "", "", nullptr},
        {"Basic integrals", "int 1/x dx = ln|x| + C;  int e^x dx = e^x + C", {}, "", "", nullptr},
        {"Trig integrals", "int sin x dx = -cos x + C;  int cos x dx = sin x + C", {}, "", "", nullptr},
        {"Integration by parts", "int u dv = u v - int v du", {}, "", "", nullptr},
        {"Fundamental theorem of calculus", "int[a,b] f(x) dx = F(b) - F(a)", {}, "", "", nullptr},
        {"L'Hopital's rule", "lim f/g = lim f'/g'  (0/0 or inf/inf)", {}, "", "", nullptr},
        {"Taylor series", "f(x) = sum[n=0..inf] f^(n)(a) (x - a)^n / n!", {}, "", "", nullptr},
        {"Maclaurin: e^x", "e^x = 1 + x + x^2/2! + x^3/3! + ...", {}, "", "", nullptr},
        {"Maclaurin: sin x and cos x", "sin x = x - x^3/3! + x^5/5! - ...;  cos x = 1 - x^2/2! + x^4/4! - ...", {}, "", "", nullptr},
        {"Laplace: step and ramp", "L{1} = 1/s;  L{t} = 1/s^2", {}, "", "", nullptr},
        {"Laplace: exponential", "L{e^(at)} = 1 / (s - a)", {}, "", "", nullptr},
        {"Laplace: sine and cosine", "L{sin(wt)} = w / (s^2 + w^2);  L{cos(wt)} = s / (s^2 + w^2)", {}, "", "", nullptr},
        {"Laplace: derivative", "L{f'(t)} = s F(s) - f(0)", {}, "", "", nullptr},
        {"Fourier series coefficients", "a_n = (2/T) int f(t) cos(n w0 t) dt;  b_n = (2/T) int f(t) sin(n w0 t) dt", {}, "", "", nullptr},
        {"Dot product", "A . B = |A||B| cos(theta) = Ax Bx + Ay By + Az Bz", {}, "", "", nullptr},
        {"Cross product magnitude", "|A x B| = |A||B| sin(theta)", {}, "", "", nullptr}
    }});

    // ------------------------------------------------------------------ 4
    L.push_back({"Kinematics & Dynamics", {
        {"Final velocity (constant accel.)", "v = v0 + a t", {VR("v0","initial velocity (m/s)"),VR("a","acceleration (m/s^2)"),VR("t","time (s)")}, "v", "m/s", FN(v[0] + v[1]*v[2])},
        {"Displacement (constant accel.)", "s = v0 t + 1/2 a t^2", {VR("v0","initial velocity (m/s)"),VR("a","acceleration (m/s^2)"),VR("t","time (s)")}, "s", "m", FN(v[0]*v[2] + 0.5*v[1]*sq(v[2]))},
        {"Final velocity (no time)", "v = sqrt(v0^2 + 2 a s)", {VR("v0","initial velocity (m/s)"),VR("a","acceleration (m/s^2)"),VR("s","displacement (m)")}, "v", "m/s", FN(sqrt(sq(v[0]) + 2*v[1]*v[2]))},
        {"Average speed", "v = d / t", {VR("d","distance (m)"),VR("t","time (s)")}, "v", "m/s", FN(v[0]/v[1])},
        {"Projectile range", "R = v0^2 sin(2 theta) / g", {VR("v0","launch speed (m/s)"),VR("theta","launch angle (deg)")}, "R", "m", FN(sq(v[0])*sin(D2R(2*v[1])) / G_ACC)},
        {"Projectile maximum height", "H = v0^2 sin^2(theta) / (2 g)", {VR("v0","launch speed (m/s)"),VR("theta","launch angle (deg)")}, "H", "m", FN(sq(v[0])*sq(sin(D2R(v[1]))) / (2*G_ACC))},
        {"Projectile time of flight", "T = 2 v0 sin(theta) / g", {VR("v0","launch speed (m/s)"),VR("theta","launch angle (deg)")}, "T", "s", FN(2*v[0]*sin(D2R(v[1])) / G_ACC)},
        {"Free-fall speed from height", "v = sqrt(2 g h)", {VR("h","drop height (m)")}, "v", "m/s", FN(sqrt(2*G_ACC*v[0]))},
        {"Free-fall time from height", "t = sqrt(2 h / g)", {VR("h","drop height (m)")}, "t", "s", FN(sqrt(2*v[0]/G_ACC))},
        {"Newton's second law", "F = m a", {VR("m","mass (kg)"),VR("a","acceleration (m/s^2)")}, "F", "N", FN(v[0]*v[1])},
        {"Weight", "W = m g", {VR("m","mass (kg)")}, "W", "N", FN(v[0]*G_ACC)},
        {"Friction force", "f = mu N", {VR("mu","friction coefficient"),VR("N","normal force (N)")}, "f", "N", FN(v[0]*v[1])},
        {"Acceleration on an incline", "a = g (sin(theta) - mu cos(theta))", {VR("theta","incline angle (deg)"),VR("mu","kinetic friction coeff.")}, "a", "m/s^2", FN(G_ACC*(sin(D2R(v[0])) - v[1]*cos(D2R(v[0]))))},
        {"Linear momentum", "p = m v", {VR("m","mass (kg)"),VR("v","velocity (m/s)")}, "p", "kg*m/s", FN(v[0]*v[1])},
        {"Impulse", "J = F dt", {VR("F","force (N)"),VR("dt","time interval (s)")}, "J", "N*s", FN(v[0]*v[1])},
        {"Kinetic energy", "KE = 1/2 m v^2", {VR("m","mass (kg)"),VR("v","speed (m/s)")}, "KE", "J", FN(0.5*v[0]*sq(v[1]))},
        {"Gravitational potential energy", "PE = m g h", {VR("m","mass (kg)"),VR("h","height (m)")}, "PE", "J", FN(v[0]*G_ACC*v[1])},
        {"Work-energy theorem", "W = 1/2 m (v^2 - v0^2)", {VR("m","mass (kg)"),VR("v0","initial speed (m/s)"),VR("v","final speed (m/s)")}, "W", "J", FN(0.5*v[0]*(sq(v[2]) - sq(v[1])))},
        {"Work done by a force", "W = F d cos(theta)", {VR("F","force (N)"),VR("d","distance (m)"),VR("theta","angle (deg)")}, "W", "J", FN(v[0]*v[1]*cos(D2R(v[2])))},
        {"Average power (work / time)", "P = W / t", {VR("W","work (J)"),VR("t","time (s)")}, "P", "W", FN(v[0]/v[1])},
        {"Power (force x velocity)", "P = F v", {VR("F","force (N)"),VR("v","velocity (m/s)")}, "P", "W", FN(v[0]*v[1])},
        {"Mechanical efficiency", "eff = (P_out / P_in) x 100", {VR("Pout","output power"),VR("Pin","input power")}, "eff", "%", FN(v[0]/v[1]*100)},
        {"Centripetal acceleration", "a_c = v^2 / r", {VR("v","speed (m/s)"),VR("r","radius (m)")}, "a_c", "m/s^2", FN(sq(v[0])/v[1])},
        {"Centripetal force", "F_c = m v^2 / r", {VR("m","mass (kg)"),VR("v","speed (m/s)"),VR("r","radius (m)")}, "F_c", "N", FN(v[0]*sq(v[1])/v[2])},
        {"Elastic collision (v1 after)", "v1' = ((m1 - m2) v1 + 2 m2 v2) / (m1 + m2)", {VR("m1","mass 1 (kg)"),VR("m2","mass 2 (kg)"),VR("v1","velocity 1 (m/s)"),VR("v2","velocity 2 (m/s)")}, "v1'", "m/s", FN(((v[0]-v[1])*v[2] + 2*v[1]*v[3]) / (v[0]+v[1]))},
        {"Perfectly inelastic collision", "v = (m1 v1 + m2 v2) / (m1 + m2)", {VR("m1","mass 1 (kg)"),VR("v1","velocity 1 (m/s)"),VR("m2","mass 2 (kg)"),VR("v2","velocity 2 (m/s)")}, "v", "m/s", FN((v[0]*v[1] + v[2]*v[3]) / (v[0]+v[2]))},
        {"Newton's law of gravitation", "F = G m1 m2 / r^2", {VR("m1","mass 1 (kg)"),VR("m2","mass 2 (kg)"),VR("r","distance (m)")}, "F", "N", FN(G_GRAV*v[0]*v[1]/sq(v[2]))},
        {"Orbital speed", "v = sqrt(G M / r)", {VR("M","central mass (kg)"),VR("r","orbit radius (m)")}, "v", "m/s", FN(sqrt(G_GRAV*v[0]/v[1]))},
        {"Escape velocity", "v = sqrt(2 G M / r)", {VR("M","planet mass (kg)"),VR("r","planet radius (m)")}, "v", "m/s", FN(sqrt(2*G_GRAV*v[0]/v[1]))},
        {"Spring force (Hooke's law)", "F = k x", {VR("k","spring constant (N/m)"),VR("x","extension (m)")}, "F", "N", FN(v[0]*v[1])},
        {"Spring potential energy", "U = 1/2 k x^2", {VR("k","spring constant (N/m)"),VR("x","extension (m)")}, "U", "J", FN(0.5*v[0]*sq(v[1]))}
    }});

    // ------------------------------------------------------------------ 5
    L.push_back({"Rotation & Vibrations", {
        {"Angular velocity from frequency", "w = 2 pi f", {VR("f","frequency (Hz)")}, "w", "rad/s", FN(2*PI*v[0])},
        {"Angular velocity from rpm", "w = 2 pi N / 60", {VR("N","speed (rpm)")}, "w", "rad/s", FN(2*PI*v[0]/60)},
        {"Period from frequency", "T = 1 / f", {VR("f","frequency (Hz)")}, "T", "s", FN(1/v[0])},
        {"Linear speed in rotation", "v = w r", {VR("w","angular velocity (rad/s)"),VR("r","radius (m)")}, "v", "m/s", FN(v[0]*v[1])},
        {"Angular velocity (const. alpha)", "w = w0 + alpha t", {VR("w0","initial w (rad/s)"),VR("alpha","angular accel. (rad/s^2)"),VR("t","time (s)")}, "w", "rad/s", FN(v[0] + v[1]*v[2])},
        {"Angular displacement", "theta = w0 t + 1/2 alpha t^2", {VR("w0","initial w (rad/s)"),VR("alpha","angular accel. (rad/s^2)"),VR("t","time (s)")}, "theta", "rad", FN(v[0]*v[2] + 0.5*v[1]*sq(v[2]))},
        {"Torque from force", "tau = r F sin(theta)", {VR("r","lever arm (m)"),VR("F","force (N)"),VR("theta","angle (deg)")}, "tau", "N*m", FN(v[0]*v[1]*sin(D2R(v[2])))},
        {"Torque (I x alpha)", "tau = I alpha", {VR("I","moment of inertia (kg*m^2)"),VR("alpha","angular accel. (rad/s^2)")}, "tau", "N*m", FN(v[0]*v[1])},
        {"Inertia: point mass", "I = m r^2", {VR("m","mass (kg)"),VR("r","radius (m)")}, "I", "kg*m^2", FN(v[0]*sq(v[1]))},
        {"Inertia: solid cylinder/disk", "I = 1/2 m r^2", {VR("m","mass (kg)"),VR("r","radius (m)")}, "I", "kg*m^2", FN(0.5*v[0]*sq(v[1]))},
        {"Inertia: thin hoop/hollow cyl.", "I = m r^2", {VR("m","mass (kg)"),VR("r","radius (m)")}, "I", "kg*m^2", FN(v[0]*sq(v[1]))},
        {"Inertia: solid sphere", "I = 2/5 m r^2", {VR("m","mass (kg)"),VR("r","radius (m)")}, "I", "kg*m^2", FN(0.4*v[0]*sq(v[1]))},
        {"Inertia: thin rod (center)", "I = 1/12 m L^2", {VR("m","mass (kg)"),VR("L","length (m)")}, "I", "kg*m^2", FN(v[0]*sq(v[1])/12)},
        {"Inertia: thin rod (end)", "I = 1/3 m L^2", {VR("m","mass (kg)"),VR("L","length (m)")}, "I", "kg*m^2", FN(v[0]*sq(v[1])/3)},
        {"Parallel axis theorem", "I = I_cm + m d^2", {VR("Icm","inertia about center (kg*m^2)"),VR("m","mass (kg)"),VR("d","axis offset (m)")}, "I", "kg*m^2", FN(v[0] + v[1]*sq(v[2]))},
        {"Rotational kinetic energy", "KE = 1/2 I w^2", {VR("I","inertia (kg*m^2)"),VR("w","angular velocity (rad/s)")}, "KE", "J", FN(0.5*v[0]*sq(v[1]))},
        {"Angular momentum", "L = I w", {VR("I","inertia (kg*m^2)"),VR("w","angular velocity (rad/s)")}, "L", "kg*m^2/s", FN(v[0]*v[1])},
        {"Power from torque", "P = tau w", {VR("tau","torque (N*m)"),VR("w","angular velocity (rad/s)")}, "P", "W", FN(v[0]*v[1])},
        {"Torque from power and rpm", "T = P / (2 pi N / 60)", {VR("P","power (W)"),VR("N","speed (rpm)")}, "T", "N*m", FN(v[0]*60 / (2*PI*v[1]))},
        {"Gear train output speed", "N2 = N1 (T1 / T2)", {VR("N1","input speed (rpm)"),VR("T1","teeth on gear 1"),VR("T2","teeth on gear 2")}, "N2", "rpm", FN(v[0]*v[1]/v[2])},
        {"Belt/pulley output speed", "N2 = N1 (D1 / D2)", {VR("N1","input speed (rpm)"),VR("D1","diameter 1"),VR("D2","diameter 2")}, "N2", "rpm", FN(v[0]*v[1]/v[2])},
        {"Simple pendulum period", "T = 2 pi sqrt(L / g)", {VR("L","length (m)")}, "T", "s", FN(2*PI*sqrt(v[0]/G_ACC))},
        {"Spring-mass period", "T = 2 pi sqrt(m / k)", {VR("m","mass (kg)"),VR("k","spring constant (N/m)")}, "T", "s", FN(2*PI*sqrt(v[0]/v[1]))},
        {"Natural frequency (spring-mass)", "fn = (1 / 2 pi) sqrt(k / m)", {VR("k","stiffness (N/m)"),VR("m","mass (kg)")}, "fn", "Hz", FN(sqrt(v[0]/v[1]) / (2*PI))},
        {"Damping ratio", "zeta = c / (2 sqrt(k m))", {VR("c","damping coeff. (N*s/m)"),VR("k","stiffness (N/m)"),VR("m","mass (kg)")}, "zeta", "", FN(v[0] / (2*sqrt(v[1]*v[2])))},
        {"SHM displacement", "x = A cos(w t)", {VR("A","amplitude"),VR("w","angular freq. (rad/s)"),VR("t","time (s)")}, "x", "", FN(v[0]*cos(v[1]*v[2]))},
        {"SHM maximum speed", "v_max = A w", {VR("A","amplitude"),VR("w","angular freq. (rad/s)")}, "v_max", "", FN(v[0]*v[1])}
    }});

    // ------------------------------------------------------------------ 6
    L.push_back({"Statics & Strength of Materials", {
        {"Resultant of perpendicular forces", "R = sqrt(Fx^2 + Fy^2)", {VR("Fx","x force (N)"),VR("Fy","y force (N)")}, "R", "N", FN(sqrt(sq(v[0]) + sq(v[1])))},
        {"Moment of a force", "M = F d", {VR("F","force (N)"),VR("d","perpendicular distance (m)")}, "M", "N*m", FN(v[0]*v[1])},
        {"Centroid of two areas", "y_bar = (A1 y1 + A2 y2) / (A1 + A2)", {VR("A1","area 1"),VR("y1","centroid 1"),VR("A2","area 2"),VR("y2","centroid 2")}, "y_bar", "", FN((v[0]*v[1] + v[2]*v[3]) / (v[0]+v[2]))},
        {"Normal stress", "sigma = F / A", {VR("F","axial force (N)"),VR("A","area (m^2)")}, "sigma", "Pa", FN(v[0]/v[1])},
        {"Shear stress", "tau = V / A", {VR("V","shear force (N)"),VR("A","area (m^2)")}, "tau", "Pa", FN(v[0]/v[1])},
        {"Normal strain", "eps = dL / L0", {VR("dL","change in length"),VR("L0","original length")}, "eps", "", FN(v[0]/v[1])},
        {"Hooke's law (stress)", "sigma = E eps", {VR("E","Young's modulus (Pa)"),VR("eps","strain")}, "sigma", "Pa", FN(v[0]*v[1])},
        {"Axial deformation", "dL = F L / (A E)", {VR("F","force (N)"),VR("L","length (m)"),VR("A","area (m^2)"),VR("E","modulus (Pa)")}, "dL", "m", FN(v[0]*v[1] / (v[2]*v[3]))},
        {"Poisson's ratio", "nu = - eps_lateral / eps_axial", {VR("eps_lat","lateral strain"),VR("eps_ax","axial strain")}, "nu", "", FN(-v[0]/v[1])},
        {"Shear modulus", "G = E / (2 (1 + nu))", {VR("E","Young's modulus (Pa)"),VR("nu","Poisson's ratio")}, "G", "Pa", FN(v[0] / (2*(1 + v[1])))},
        {"Bulk modulus", "K = E / (3 (1 - 2 nu))", {VR("E","Young's modulus (Pa)"),VR("nu","Poisson's ratio")}, "K", "Pa", FN(v[0] / (3*(1 - 2*v[1])))},
        {"Thermal expansion", "dL = alpha L dT", {VR("alpha","expansion coeff. (1/K)"),VR("L","length"),VR("dT","temp. change (K)")}, "dL", "", FN(v[0]*v[1]*v[2])},
        {"Thermal stress", "sigma = E alpha dT", {VR("E","modulus (Pa)"),VR("alpha","expansion coeff. (1/K)"),VR("dT","temp. change (K)")}, "sigma", "Pa", FN(v[0]*v[1]*v[2])},
        {"Factor of safety", "FS = sigma_ultimate / sigma_allowable", {VR("s_ult","ultimate stress"),VR("s_all","allowable stress")}, "FS", "", FN(v[0]/v[1])},
        {"Axial strain energy", "U = F^2 L / (2 A E)", {VR("F","force (N)"),VR("L","length (m)"),VR("A","area (m^2)"),VR("E","modulus (Pa)")}, "U", "J", FN(sq(v[0])*v[1] / (2*v[2]*v[3]))},
        {"Bending (flexure) stress", "sigma = M y / I", {VR("M","moment (N*m)"),VR("y","distance from axis (m)"),VR("I","area inertia (m^4)")}, "sigma", "Pa", FN(v[0]*v[1]/v[2])},
        {"Area inertia: rectangle", "I = b h^3 / 12", {VR("b","width"),VR("h","height")}, "I", "", FN(v[0]*pow(v[1],3)/12)},
        {"Area inertia: solid circle", "I = pi d^4 / 64", {VR("d","diameter")}, "I", "", FN(PI*pow(v[0],4)/64)},
        {"Polar moment: solid shaft", "J = pi d^4 / 32", {VR("d","diameter")}, "J", "", FN(PI*pow(v[0],4)/32)},
        {"Polar moment: hollow shaft", "J = pi (D^4 - d^4) / 32", {VR("D","outer diameter"),VR("d","inner diameter")}, "J", "", FN(PI*(pow(v[0],4) - pow(v[1],4))/32)},
        {"Torsional shear stress", "tau = T r / J", {VR("T","torque (N*m)"),VR("r","radius (m)"),VR("J","polar moment (m^4)")}, "tau", "Pa", FN(v[0]*v[1]/v[2])},
        {"Angle of twist", "phi = T L / (J G)", {VR("T","torque (N*m)"),VR("L","length (m)"),VR("J","polar moment (m^4)"),VR("G","shear modulus (Pa)")}, "phi", "rad", FN(v[0]*v[1] / (v[2]*v[3]))},
        {"SS beam, center load: max moment", "M = P L / 4", {VR("P","load (N)"),VR("L","span (m)")}, "M", "N*m", FN(v[0]*v[1]/4)},
        {"SS beam, center load: deflection", "d = P L^3 / (48 E I)", {VR("P","load (N)"),VR("L","span (m)"),VR("E","modulus (Pa)"),VR("I","inertia (m^4)")}, "d", "m", FN(v[0]*pow(v[1],3) / (48*v[2]*v[3]))},
        {"SS beam, UDL: reaction", "R = w L / 2", {VR("w","load per length (N/m)"),VR("L","span (m)")}, "R", "N", FN(v[0]*v[1]/2)},
        {"SS beam, UDL: max moment", "M = w L^2 / 8", {VR("w","load per length (N/m)"),VR("L","span (m)")}, "M", "N*m", FN(v[0]*sq(v[1])/8)},
        {"SS beam, UDL: deflection", "d = 5 w L^4 / (384 E I)", {VR("w","load per length (N/m)"),VR("L","span (m)"),VR("E","modulus (Pa)"),VR("I","inertia (m^4)")}, "d", "m", FN(5*v[0]*pow(v[1],4) / (384*v[2]*v[3]))},
        {"Cantilever, end load: max moment", "M = P L", {VR("P","load (N)"),VR("L","length (m)")}, "M", "N*m", FN(v[0]*v[1])},
        {"Cantilever, end load: deflection", "d = P L^3 / (3 E I)", {VR("P","load (N)"),VR("L","length (m)"),VR("E","modulus (Pa)"),VR("I","inertia (m^4)")}, "d", "m", FN(v[0]*pow(v[1],3) / (3*v[2]*v[3]))},
        {"Cantilever, UDL: max moment", "M = w L^2 / 2", {VR("w","load per length (N/m)"),VR("L","length (m)")}, "M", "N*m", FN(v[0]*sq(v[1])/2)},
        {"Cantilever, UDL: deflection", "d = w L^4 / (8 E I)", {VR("w","load per length (N/m)"),VR("L","length (m)"),VR("E","modulus (Pa)"),VR("I","inertia (m^4)")}, "d", "m", FN(v[0]*pow(v[1],4) / (8*v[2]*v[3]))},
        {"Euler critical buckling load", "Pcr = pi^2 E I / (K L)^2", {VR("E","modulus (Pa)"),VR("I","min. inertia (m^4)"),VR("K","effective length factor"),VR("L","length (m)")}, "Pcr", "N", FN(sq(PI)*v[0]*v[1] / sq(v[2]*v[3]))},
        {"Slenderness ratio", "SR = K L / r", {VR("K","effective length factor"),VR("L","length"),VR("r","radius of gyration")}, "SR", "", FN(v[0]*v[1]/v[2])},
        {"Thin cylinder: hoop stress", "sigma_h = p r / t", {VR("p","pressure (Pa)"),VR("r","radius (m)"),VR("t","wall thickness (m)")}, "sigma_h", "Pa", FN(v[0]*v[1]/v[2])},
        {"Thin cylinder: longitudinal stress", "sigma_L = p r / (2 t)", {VR("p","pressure (Pa)"),VR("r","radius (m)"),VR("t","wall thickness (m)")}, "sigma_L", "Pa", FN(v[0]*v[1]/(2*v[2]))},
        {"Principal stress 1 (2D)", "s1 = (sx + sy)/2 + sqrt(((sx - sy)/2)^2 + txy^2)", {VR("sx","normal stress x"),VR("sy","normal stress y"),VR("txy","shear stress")}, "s1", "", FN((v[0]+v[1])/2 + sqrt(sq((v[0]-v[1])/2) + sq(v[2])))},
        {"Principal stress 2 (2D)", "s2 = (sx + sy)/2 - sqrt(((sx - sy)/2)^2 + txy^2)", {VR("sx","normal stress x"),VR("sy","normal stress y"),VR("txy","shear stress")}, "s2", "", FN((v[0]+v[1])/2 - sqrt(sq((v[0]-v[1])/2) + sq(v[2])))},
        {"Maximum in-plane shear stress", "t_max = sqrt(((sx - sy)/2)^2 + txy^2)", {VR("sx","normal stress x"),VR("sy","normal stress y"),VR("txy","shear stress")}, "t_max", "", FN(sqrt(sq((v[0]-v[1])/2) + sq(v[2])))},
        {"Von Mises stress (2D)", "s_vm = sqrt(sx^2 - sx sy + sy^2 + 3 txy^2)", {VR("sx","normal stress x"),VR("sy","normal stress y"),VR("txy","shear stress")}, "s_vm", "", FN(sqrt(sq(v[0]) - v[0]*v[1] + sq(v[1]) + 3*sq(v[2])))}
    }});

    // ------------------------------------------------------------------ 7
    L.push_back({"Fluid Mechanics", {
        {"Density", "rho = m / V", {VR("m","mass (kg)"),VR("V","volume (m^3)")}, "rho", "kg/m^3", FN(v[0]/v[1])},
        {"Specific gravity", "SG = rho / rho_water (1000)", {VR("rho","density (kg/m^3)")}, "SG", "", FN(v[0]/1000.0)},
        {"Pressure", "P = F / A", {VR("F","force (N)"),VR("A","area (m^2)")}, "P", "Pa", FN(v[0]/v[1])},
        {"Hydrostatic pressure", "P = rho g h", {VR("rho","density (kg/m^3)"),VR("h","depth (m)")}, "P", "Pa", FN(v[0]*G_ACC*v[1])},
        {"Absolute pressure", "P_abs = P_gauge + P_atm", {VR("Pg","gauge pressure (Pa)")}, "P_abs", "Pa", FN(v[0] + P_ATM)},
        {"Buoyant force", "Fb = rho g V", {VR("rho","fluid density (kg/m^3)"),VR("V","displaced volume (m^3)")}, "Fb", "N", FN(v[0]*G_ACC*v[1])},
        {"Hydrostatic force on a wall", "F = 1/2 rho g b h^2", {VR("rho","density (kg/m^3)"),VR("b","wall width (m)"),VR("h","fluid depth (m)")}, "F", "N", FN(0.5*v[0]*G_ACC*v[1]*sq(v[2]))},
        {"Volume flow rate", "Q = A v", {VR("A","area (m^2)"),VR("v","velocity (m/s)")}, "Q", "m^3/s", FN(v[0]*v[1])},
        {"Continuity equation", "v2 = A1 v1 / A2", {VR("A1","area 1"),VR("v1","velocity 1 (m/s)"),VR("A2","area 2")}, "v2", "m/s", FN(v[0]*v[1]/v[2])},
        {"Pipe velocity from flow", "v = 4 Q / (pi D^2)", {VR("Q","flow (m^3/s)"),VR("D","diameter (m)")}, "v", "m/s", FN(4*v[0] / (PI*sq(v[1])))},
        {"Bernoulli (find P2)", "P2 = P1 + 1/2 rho (v1^2 - v2^2) + rho g (h1 - h2)", {VR("P1","pressure 1 (Pa)"),VR("rho","density (kg/m^3)"),VR("v1","velocity 1 (m/s)"),VR("v2","velocity 2 (m/s)"),VR("h1","height 1 (m)"),VR("h2","height 2 (m)")}, "P2", "Pa", FN(v[0] + 0.5*v[1]*(sq(v[2]) - sq(v[3])) + v[1]*G_ACC*(v[4] - v[5]))},
        {"Torricelli's theorem", "v = sqrt(2 g h)", {VR("h","fluid head (m)")}, "v", "m/s", FN(sqrt(2*G_ACC*v[0]))},
        {"Dynamic pressure", "q = 1/2 rho v^2", {VR("rho","density (kg/m^3)"),VR("v","velocity (m/s)")}, "q", "Pa", FN(0.5*v[0]*sq(v[1]))},
        {"Reynolds number", "Re = rho v D / mu", {VR("rho","density (kg/m^3)"),VR("v","velocity (m/s)"),VR("D","diameter (m)"),VR("mu","dynamic viscosity (Pa*s)")}, "Re", "", FN(v[0]*v[1]*v[2]/v[3])},
        {"Kinematic viscosity", "nu = mu / rho", {VR("mu","dynamic viscosity (Pa*s)"),VR("rho","density (kg/m^3)")}, "nu", "m^2/s", FN(v[0]/v[1])},
        {"Darcy-Weisbach head loss", "hf = f (L / D) v^2 / (2 g)", {VR("f","friction factor"),VR("L","pipe length (m)"),VR("D","diameter (m)"),VR("v","velocity (m/s)")}, "hf", "m", FN(v[0]*(v[1]/v[2])*sq(v[3]) / (2*G_ACC))},
        {"Hagen-Poiseuille pressure drop", "dP = 128 mu L Q / (pi D^4)", {VR("mu","viscosity (Pa*s)"),VR("L","length (m)"),VR("Q","flow (m^3/s)"),VR("D","diameter (m)")}, "dP", "Pa", FN(128*v[0]*v[1]*v[2] / (PI*pow(v[3],4)))},
        {"Drag force", "Fd = 1/2 rho v^2 Cd A", {VR("rho","density (kg/m^3)"),VR("v","velocity (m/s)"),VR("Cd","drag coefficient"),VR("A","frontal area (m^2)")}, "Fd", "N", FN(0.5*v[0]*sq(v[1])*v[2]*v[3])},
        {"Lift force", "FL = 1/2 rho v^2 CL A", {VR("rho","density (kg/m^3)"),VR("v","velocity (m/s)"),VR("CL","lift coefficient"),VR("A","wing area (m^2)")}, "FL", "N", FN(0.5*v[0]*sq(v[1])*v[2]*v[3])},
        {"Terminal velocity", "vt = sqrt(2 m g / (rho Cd A))", {VR("m","mass (kg)"),VR("rho","fluid density (kg/m^3)"),VR("Cd","drag coefficient"),VR("A","frontal area (m^2)")}, "vt", "m/s", FN(sqrt(2*v[0]*G_ACC / (v[1]*v[2]*v[3])))},
        {"Hydraulic press", "F2 = F1 (A2 / A1)", {VR("F1","input force (N)"),VR("A1","input area"),VR("A2","output area")}, "F2", "N", FN(v[0]*v[2]/v[1])},
        {"Hydraulic power", "P = rho g Q H", {VR("rho","density (kg/m^3)"),VR("Q","flow (m^3/s)"),VR("H","head (m)")}, "P", "W", FN(v[0]*G_ACC*v[1]*v[2])},
        {"Pump input power", "P = rho g Q H / eta", {VR("rho","density (kg/m^3)"),VR("Q","flow (m^3/s)"),VR("H","head (m)"),VR("eta","pump efficiency (0-1)")}, "P", "W", FN(v[0]*G_ACC*v[1]*v[2]/v[3])},
        {"Manning's equation (flow)", "Q = (1/n) A R^(2/3) S^(1/2)", {VR("n","Manning roughness"),VR("A","flow area (m^2)"),VR("R","hydraulic radius (m)"),VR("S","slope (m/m)")}, "Q", "m^3/s", FN(v[1]*pow(v[2], 2.0/3.0)*sqrt(v[3]) / v[0])},
        {"Mach number", "M = v / a", {VR("v","speed (m/s)"),VR("a","speed of sound (m/s)")}, "M", "", FN(v[0]/v[1])},
        {"Speed of sound in a gas", "a = sqrt(gamma R T)", {VR("gamma","heat capacity ratio"),VR("R","specific gas const. (J/kg*K)"),VR("T","temperature (K)")}, "a", "m/s", FN(sqrt(v[0]*v[1]*v[2]))}
    }});

    // ------------------------------------------------------------------ 8
    L.push_back({"Thermodynamics & Heat Transfer", {
        {"Ideal gas: pressure", "P = n R T / V", {VR("n","moles"),VR("T","temperature (K)"),VR("V","volume (m^3)")}, "P", "Pa", FN(v[0]*R_GAS*v[1]/v[2])},
        {"Ideal gas: volume", "V = n R T / P", {VR("n","moles"),VR("T","temperature (K)"),VR("P","pressure (Pa)")}, "V", "m^3", FN(v[0]*R_GAS*v[1]/v[2])},
        {"Ideal gas: moles", "n = P V / (R T)", {VR("P","pressure (Pa)"),VR("V","volume (m^3)"),VR("T","temperature (K)")}, "n", "mol", FN(v[0]*v[1] / (R_GAS*v[2]))},
        {"Ideal gas: temperature", "T = P V / (n R)", {VR("P","pressure (Pa)"),VR("V","volume (m^3)"),VR("n","moles")}, "T", "K", FN(v[0]*v[1] / (v[2]*R_GAS))},
        {"Heat (sensible)", "Q = m c dT", {VR("m","mass (kg)"),VR("c","specific heat (J/kg*K)"),VR("dT","temp. change (K)")}, "Q", "J", FN(v[0]*v[1]*v[2])},
        {"Heat (latent)", "Q = m L", {VR("m","mass (kg)"),VR("L","latent heat (J/kg)")}, "Q", "J", FN(v[0]*v[1])},
        {"Mixing final temperature", "T = (m1 c1 T1 + m2 c2 T2) / (m1 c1 + m2 c2)", {VR("m1","mass 1"),VR("c1","spec. heat 1"),VR("T1","temp. 1"),VR("m2","mass 2"),VR("c2","spec. heat 2"),VR("T2","temp. 2")}, "T", "", FN((v[0]*v[1]*v[2] + v[3]*v[4]*v[5]) / (v[0]*v[1] + v[3]*v[4]))},
        {"Conduction (Fourier's law)", "Q = k A dT / L", {VR("k","conductivity (W/m*K)"),VR("A","area (m^2)"),VR("dT","temp. difference (K)"),VR("L","thickness (m)")}, "Q", "W", FN(v[0]*v[1]*v[2]/v[3])},
        {"Conduction thermal resistance", "R = L / (k A)", {VR("L","thickness (m)"),VR("k","conductivity (W/m*K)"),VR("A","area (m^2)")}, "R", "K/W", FN(v[0] / (v[1]*v[2]))},
        {"Composite wall (2 layers)", "Q = dT / (L1/(k1 A) + L2/(k2 A))", {VR("dT","temp. difference (K)"),VR("A","area (m^2)"),VR("L1","thickness 1 (m)"),VR("k1","conductivity 1"),VR("L2","thickness 2 (m)"),VR("k2","conductivity 2")}, "Q", "W", FN(v[0] / (v[2]/(v[3]*v[1]) + v[4]/(v[5]*v[1])))},
        {"Convection (Newton's cooling)", "Q = h A dT", {VR("h","convection coeff. (W/m^2*K)"),VR("A","area (m^2)"),VR("dT","temp. difference (K)")}, "Q", "W", FN(v[0]*v[1]*v[2])},
        {"Radiation emitted", "Q = eps sigma A T^4", {VR("eps","emissivity (0-1)"),VR("A","area (m^2)"),VR("T","temperature (K)")}, "Q", "W", FN(v[0]*SIGMA_SB*v[1]*pow(v[2],4))},
        {"Net radiation exchange", "Q = eps sigma A (Th^4 - Tc^4)", {VR("eps","emissivity (0-1)"),VR("A","area (m^2)"),VR("Th","hot temp. (K)"),VR("Tc","cold temp. (K)")}, "Q", "W", FN(v[0]*SIGMA_SB*v[1]*(pow(v[2],4) - pow(v[3],4)))},
        {"Biot number", "Bi = h L / k", {VR("h","convection coeff."),VR("L","characteristic length (m)"),VR("k","conductivity")}, "Bi", "", FN(v[0]*v[1]/v[2])},
        {"Prandtl number", "Pr = cp mu / k", {VR("cp","specific heat (J/kg*K)"),VR("mu","viscosity (Pa*s)"),VR("k","conductivity (W/m*K)")}, "Pr", "", FN(v[0]*v[1]/v[2])},
        {"First law of thermodynamics", "dU = Q - W", {VR("Q","heat added (J)"),VR("W","work done by system (J)")}, "dU", "J", FN(v[0] - v[1])},
        {"Isobaric work", "W = P dV", {VR("P","pressure (Pa)"),VR("dV","volume change (m^3)")}, "W", "J", FN(v[0]*v[1])},
        {"Isothermal work (ideal gas)", "W = n R T ln(V2 / V1)", {VR("n","moles"),VR("T","temperature (K)"),VR("V1","initial volume"),VR("V2","final volume")}, "W", "J", FN(v[0]*R_GAS*v[1]*log(v[3]/v[2]))},
        {"Adiabatic: final pressure", "P2 = P1 (V1 / V2)^gamma", {VR("P1","initial pressure"),VR("V1","initial volume"),VR("V2","final volume"),VR("gamma","heat capacity ratio")}, "P2", "", FN(v[0]*pow(v[1]/v[2], v[3]))},
        {"Adiabatic: final temperature", "T2 = T1 (V1 / V2)^(gamma - 1)", {VR("T1","initial temp. (K)"),VR("V1","initial volume"),VR("V2","final volume"),VR("gamma","heat capacity ratio")}, "T2", "K", FN(v[0]*pow(v[1]/v[2], v[3]-1))},
        {"Specific heat at const. volume", "cv = cp - R", {VR("cp","cp (J/kg*K)"),VR("R","gas constant (J/kg*K)")}, "cv", "J/kg*K", FN(v[0] - v[1])},
        {"Heat capacity ratio", "gamma = cp / cv", {VR("cp","cp"),VR("cv","cv")}, "gamma", "", FN(v[0]/v[1])},
        {"Thermal efficiency", "eta = (W_net / Q_in) x 100", {VR("W","net work output"),VR("Qin","heat input")}, "eta", "%", FN(v[0]/v[1]*100)},
        {"Carnot efficiency", "eta = (1 - Tc / Th) x 100", {VR("Tc","cold temp. (K)"),VR("Th","hot temp. (K)")}, "eta", "%", FN((1 - v[0]/v[1])*100)},
        {"Otto cycle efficiency", "eta = (1 - 1 / r^(gamma - 1)) x 100", {VR("r","compression ratio"),VR("gamma","heat capacity ratio")}, "eta", "%", FN((1 - 1/pow(v[0], v[1]-1))*100)},
        {"Refrigerator COP", "COP = Qc / W", {VR("Qc","heat removed"),VR("W","work input")}, "COP", "", FN(v[0]/v[1])},
        {"Carnot refrigerator COP", "COP = Tc / (Th - Tc)", {VR("Tc","cold temp. (K)"),VR("Th","hot temp. (K)")}, "COP", "", FN(v[0] / (v[1]-v[0]))},
        {"Carnot heat pump COP", "COP = Th / (Th - Tc)", {VR("Th","hot temp. (K)"),VR("Tc","cold temp. (K)")}, "COP", "", FN(v[0] / (v[0]-v[1]))},
        {"Entropy change (heat transfer)", "dS = Q / T", {VR("Q","heat (J)"),VR("T","temperature (K)")}, "dS", "J/K", FN(v[0]/v[1])},
        {"Entropy change (heating)", "dS = m c ln(T2 / T1)", {VR("m","mass (kg)"),VR("c","specific heat"),VR("T1","initial temp. (K)"),VR("T2","final temp. (K)")}, "dS", "J/K", FN(v[0]*v[1]*log(v[3]/v[2]))},
        {"Enthalpy", "H = U + P V", {VR("U","internal energy (J)"),VR("P","pressure (Pa)"),VR("V","volume (m^3)")}, "H", "J", FN(v[0] + v[1]*v[2])},
        {"Log-mean temperature difference", "LMTD = (dT1 - dT2) / ln(dT1 / dT2)", {VR("dT1","temp. difference at end 1"),VR("dT2","temp. difference at end 2")}, "LMTD", "K", FN((v[0]-v[1]) / log(v[0]/v[1]))},
        {"Heat exchanger duty", "Q = U A LMTD", {VR("U","overall coeff. (W/m^2*K)"),VR("A","area (m^2)"),VR("LMTD","log-mean temp. diff. (K)")}, "Q", "W", FN(v[0]*v[1]*v[2])}
    }});

    // ------------------------------------------------------------------ 9
    L.push_back({"Electric Circuits (DC & AC)", {
        {"Ohm's law: voltage", "V = I R", {VR("I","current (A)"),VR("R","resistance (ohm)")}, "V", "V", FN(v[0]*v[1])},
        {"Ohm's law: current", "I = V / R", {VR("V","voltage (V)"),VR("R","resistance (ohm)")}, "I", "A", FN(v[0]/v[1])},
        {"Ohm's law: resistance", "R = V / I", {VR("V","voltage (V)"),VR("I","current (A)")}, "R", "ohm", FN(v[0]/v[1])},
        {"Electric power (V x I)", "P = V I", {VR("V","voltage (V)"),VR("I","current (A)")}, "P", "W", FN(v[0]*v[1])},
        {"Electric power (I^2 R)", "P = I^2 R", {VR("I","current (A)"),VR("R","resistance (ohm)")}, "P", "W", FN(sq(v[0])*v[1])},
        {"Electric power (V^2 / R)", "P = V^2 / R", {VR("V","voltage (V)"),VR("R","resistance (ohm)")}, "P", "W", FN(sq(v[0])/v[1])},
        {"Resistors in series (3)", "Req = R1 + R2 + R3", {VR("R1","resistor 1"),VR("R2","resistor 2"),VR("R3","resistor 3")}, "Req", "ohm", FN(v[0]+v[1]+v[2])},
        {"Resistors in parallel (3)", "1/Req = 1/R1 + 1/R2 + 1/R3", {VR("R1","resistor 1"),VR("R2","resistor 2"),VR("R3","resistor 3")}, "Req", "ohm", FN(1/(1/v[0] + 1/v[1] + 1/v[2]))},
        {"Two resistors in parallel", "Req = R1 R2 / (R1 + R2)", {VR("R1","resistor 1"),VR("R2","resistor 2")}, "Req", "ohm", FN(v[0]*v[1]/(v[0]+v[1]))},
        {"Voltage divider", "Vout = Vin R2 / (R1 + R2)", {VR("Vin","input voltage (V)"),VR("R1","top resistor"),VR("R2","bottom resistor")}, "Vout", "V", FN(v[0]*v[2]/(v[1]+v[2]))},
        {"Current divider", "I1 = It R2 / (R1 + R2)", {VR("It","total current (A)"),VR("R1","branch 1 resistor"),VR("R2","branch 2 resistor")}, "I1", "A", FN(v[0]*v[2]/(v[1]+v[2]))},
        {"Wheatstone bridge", "Rx = R2 R3 / R1", {VR("R1","R1"),VR("R2","R2"),VR("R3","R3")}, "Rx", "ohm", FN(v[1]*v[2]/v[0])},
        {"Delta to Wye (node A)", "R_A = R_ab R_ca / (R_ab + R_bc + R_ca)", {VR("Rab","R_ab"),VR("Rbc","R_bc"),VR("Rca","R_ca")}, "R_A", "ohm", FN(v[0]*v[2]/(v[0]+v[1]+v[2]))},
        {"Max power transfer", "P_max = Vth^2 / (4 Rth)", {VR("Vth","Thevenin voltage (V)"),VR("Rth","Thevenin resistance (ohm)")}, "P_max", "W", FN(sq(v[0])/(4*v[1]))},
        {"Conductance", "G = 1 / R", {VR("R","resistance (ohm)")}, "G", "S", FN(1/v[0])},
        {"Wire resistance", "R = rho L / A", {VR("rho","resistivity (ohm*m)"),VR("L","length (m)"),VR("A","cross-section (m^2)")}, "R", "ohm", FN(v[0]*v[1]/v[2])},
        {"Resistance vs temperature", "R = R0 (1 + alpha dT)", {VR("R0","resistance at ref. temp."),VR("alpha","temp. coefficient (1/K)"),VR("dT","temp. change (K)")}, "R", "ohm", FN(v[0]*(1 + v[1]*v[2]))},
        {"Electrical energy", "E = P t", {VR("P","power (W)"),VR("t","time (s)")}, "E", "J", FN(v[0]*v[1])},
        {"Electricity cost", "Cost = P(kW) x hours x rate", {VR("P","power (kW)"),VR("h","hours of use"),VR("rate","price per kWh")}, "Cost", "", FN(v[0]*v[1]*v[2])},
        {"Battery runtime", "t = capacity(Ah) x V / P", {VR("Ah","capacity (Ah)"),VR("V","battery voltage (V)"),VR("P","load power (W)")}, "t", "hours", FN(v[0]*v[1]/v[2])},
        {"Charge from current", "Q = I t", {VR("I","current (A)"),VR("t","time (s)")}, "Q", "C", FN(v[0]*v[1])},
        {"Capacitor charge", "Q = C V", {VR("C","capacitance (F)"),VR("V","voltage (V)")}, "Q", "C", FN(v[0]*v[1])},
        {"Capacitor energy", "E = 1/2 C V^2", {VR("C","capacitance (F)"),VR("V","voltage (V)")}, "E", "J", FN(0.5*v[0]*sq(v[1]))},
        {"Parallel-plate capacitor", "C = eps0 eps_r A / d", {VR("eps_r","relative permittivity"),VR("A","plate area (m^2)"),VR("d","separation (m)")}, "C", "F", FN(EPS0*v[0]*v[1]/v[2])},
        {"Capacitors in series (2)", "Ceq = C1 C2 / (C1 + C2)", {VR("C1","capacitor 1"),VR("C2","capacitor 2")}, "Ceq", "F", FN(v[0]*v[1]/(v[0]+v[1]))},
        {"Capacitors in parallel (3)", "Ceq = C1 + C2 + C3", {VR("C1","capacitor 1"),VR("C2","capacitor 2"),VR("C3","capacitor 3")}, "Ceq", "F", FN(v[0]+v[1]+v[2])},
        {"Inductor energy", "E = 1/2 L I^2", {VR("L","inductance (H)"),VR("I","current (A)")}, "E", "J", FN(0.5*v[0]*sq(v[1]))},
        {"Inductor voltage", "V = L dI / dt", {VR("L","inductance (H)"),VR("dI","current change (A)"),VR("dt","time (s)")}, "V", "V", FN(v[0]*v[1]/v[2])},
        {"RC time constant", "tau = R C", {VR("R","resistance (ohm)"),VR("C","capacitance (F)")}, "tau", "s", FN(v[0]*v[1])},
        {"RL time constant", "tau = L / R", {VR("L","inductance (H)"),VR("R","resistance (ohm)")}, "tau", "s", FN(v[0]/v[1])},
        {"RC charging voltage", "V(t) = Vs (1 - e^(-t / RC))", {VR("Vs","source voltage (V)"),VR("R","resistance (ohm)"),VR("C","capacitance (F)"),VR("t","time (s)")}, "V(t)", "V", FN(v[0]*(1 - exp(-v[3]/(v[1]*v[2]))))},
        {"RC discharging voltage", "V(t) = V0 e^(-t / RC)", {VR("V0","initial voltage (V)"),VR("R","resistance (ohm)"),VR("C","capacitance (F)"),VR("t","time (s)")}, "V(t)", "V", FN(v[0]*exp(-v[3]/(v[1]*v[2])))},
        {"RL current rise", "I(t) = (V / R)(1 - e^(-R t / L))", {VR("V","source voltage (V)"),VR("R","resistance (ohm)"),VR("L","inductance (H)"),VR("t","time (s)")}, "I(t)", "A", FN((v[0]/v[1])*(1 - exp(-v[1]*v[3]/v[2])))},
        {"Capacitive reactance", "Xc = 1 / (2 pi f C)", {VR("f","frequency (Hz)"),VR("C","capacitance (F)")}, "Xc", "ohm", FN(1 / (2*PI*v[0]*v[1]))},
        {"Inductive reactance", "XL = 2 pi f L", {VR("f","frequency (Hz)"),VR("L","inductance (H)")}, "XL", "ohm", FN(2*PI*v[0]*v[1])},
        {"Series RLC impedance", "Z = sqrt(R^2 + (XL - XC)^2)", {VR("R","resistance (ohm)"),VR("XL","inductive reactance"),VR("XC","capacitive reactance")}, "Z", "ohm", FN(sqrt(sq(v[0]) + sq(v[1]-v[2])))},
        {"Impedance phase angle", "phi = atan((XL - XC) / R)", {VR("R","resistance (ohm)"),VR("XL","inductive reactance"),VR("XC","capacitive reactance")}, "phi", "deg", FN(R2D(atan((v[1]-v[2])/v[0])))},
        {"Resonant frequency (LC)", "f0 = 1 / (2 pi sqrt(L C))", {VR("L","inductance (H)"),VR("C","capacitance (F)")}, "f0", "Hz", FN(1 / (2*PI*sqrt(v[0]*v[1])))},
        {"Series RLC quality factor", "Q = (1 / R) sqrt(L / C)", {VR("R","resistance (ohm)"),VR("L","inductance (H)"),VR("C","capacitance (F)")}, "Q", "", FN(sqrt(v[1]/v[2])/v[0])},
        {"Resonance bandwidth", "BW = f0 / Q", {VR("f0","resonant freq. (Hz)"),VR("Q","quality factor")}, "BW", "Hz", FN(v[0]/v[1])},
        {"RMS from peak", "Vrms = Vp / sqrt(2)", {VR("Vp","peak value")}, "Vrms", "", FN(v[0]/sqrt(2.0))},
        {"Peak from RMS", "Vp = Vrms x sqrt(2)", {VR("Vrms","RMS value")}, "Vp", "", FN(v[0]*sqrt(2.0))},
        {"Average of rectified sine", "Vavg = 2 Vp / pi", {VR("Vp","peak value")}, "Vavg", "", FN(2*v[0]/PI)},
        {"Real (average) power", "P = V I cos(phi)", {VR("V","RMS voltage (V)"),VR("I","RMS current (A)"),VR("phi","phase angle (deg)")}, "P", "W", FN(v[0]*v[1]*cos(D2R(v[2])))},
        {"Apparent power", "S = V I", {VR("V","RMS voltage (V)"),VR("I","RMS current (A)")}, "S", "VA", FN(v[0]*v[1])},
        {"Reactive power", "Q = V I sin(phi)", {VR("V","RMS voltage (V)"),VR("I","RMS current (A)"),VR("phi","phase angle (deg)")}, "Q", "VAR", FN(v[0]*v[1]*sin(D2R(v[2])))},
        {"Power factor", "PF = P / (V I)", {VR("P","real power (W)"),VR("V","RMS voltage (V)"),VR("I","RMS current (A)")}, "PF", "", FN(v[0]/(v[1]*v[2]))},
        {"Three-phase power", "P = sqrt(3) VL IL cos(phi)", {VR("VL","line voltage (V)"),VR("IL","line current (A)"),VR("phi","phase angle (deg)")}, "P", "W", FN(sqrt(3.0)*v[0]*v[1]*cos(D2R(v[2])))},
        {"Transformer secondary voltage", "Vs = Vp (Ns / Np)", {VR("Vp","primary voltage (V)"),VR("Ns","secondary turns"),VR("Np","primary turns")}, "Vs", "V", FN(v[0]*v[1]/v[2])},
        {"Transformer secondary current", "Is = Ip (Np / Ns)", {VR("Ip","primary current (A)"),VR("Np","primary turns"),VR("Ns","secondary turns")}, "Is", "A", FN(v[0]*v[1]/v[2])},
        {"Power-factor correction capacitor", "C = P (tan(phi1) - tan(phi2)) / (2 pi f V^2)", {VR("P","real power (W)"),VR("phi1","old angle (deg)"),VR("phi2","new angle (deg)"),VR("f","frequency (Hz)"),VR("V","voltage (V)")}, "C", "F", FN(v[0]*(tan(D2R(v[1])) - tan(D2R(v[2]))) / (2*PI*v[3]*sq(v[4])))}
    }});

    // ------------------------------------------------------------------ 10
    L.push_back({"Electromagnetism", {
        {"Coulomb's law", "F = k q1 q2 / r^2", {VR("q1","charge 1 (C)"),VR("q2","charge 2 (C)"),VR("r","distance (m)")}, "F", "N", FN(K_COUL*v[0]*v[1]/sq(v[2]))},
        {"Electric field (point charge)", "E = k q / r^2", {VR("q","charge (C)"),VR("r","distance (m)")}, "E", "V/m", FN(K_COUL*v[0]/sq(v[1]))},
        {"Electric field from force", "E = F / q", {VR("F","force (N)"),VR("q","charge (C)")}, "E", "V/m", FN(v[0]/v[1])},
        {"Electric potential (point charge)", "V = k q / r", {VR("q","charge (C)"),VR("r","distance (m)")}, "V", "V", FN(K_COUL*v[0]/v[1])},
        {"Electric potential energy", "U = k q1 q2 / r", {VR("q1","charge 1 (C)"),VR("q2","charge 2 (C)"),VR("r","distance (m)")}, "U", "J", FN(K_COUL*v[0]*v[1]/v[2])},
        {"Uniform electric field", "E = V / d", {VR("V","voltage (V)"),VR("d","separation (m)")}, "E", "V/m", FN(v[0]/v[1])},
        {"Magnetic force on a wire", "F = B I L sin(theta)", {VR("B","flux density (T)"),VR("I","current (A)"),VR("L","length (m)"),VR("theta","angle (deg)")}, "F", "N", FN(v[0]*v[1]*v[2]*sin(D2R(v[3])))},
        {"Lorentz force", "F = q v B sin(theta)", {VR("q","charge (C)"),VR("v","speed (m/s)"),VR("B","flux density (T)"),VR("theta","angle (deg)")}, "F", "N", FN(v[0]*v[1]*v[2]*sin(D2R(v[3])))},
        {"Radius in a magnetic field", "r = m v / (q B)", {VR("m","mass (kg)"),VR("v","speed (m/s)"),VR("q","charge (C)"),VR("B","flux density (T)")}, "r", "m", FN(v[0]*v[1] / (v[2]*v[3]))},
        {"Field of a long straight wire", "B = mu0 I / (2 pi r)", {VR("I","current (A)"),VR("r","distance (m)")}, "B", "T", FN(MU0*v[0] / (2*PI*v[1]))},
        {"Field inside a solenoid", "B = mu0 N I / L", {VR("N","number of turns"),VR("I","current (A)"),VR("L","length (m)")}, "B", "T", FN(MU0*v[0]*v[1]/v[2])},
        {"Solenoid inductance", "L = mu0 N^2 A / l", {VR("N","number of turns"),VR("A","area (m^2)"),VR("l","length (m)")}, "L", "H", FN(MU0*sq(v[0])*v[1]/v[2])},
        {"Magnetic flux", "Phi = B A cos(theta)", {VR("B","flux density (T)"),VR("A","area (m^2)"),VR("theta","angle (deg)")}, "Phi", "Wb", FN(v[0]*v[1]*cos(D2R(v[2])))},
        {"Faraday's law (emf)", "emf = N dPhi / dt", {VR("N","turns"),VR("dPhi","flux change (Wb)"),VR("dt","time (s)")}, "emf", "V", FN(v[0]*v[1]/v[2])},
        {"Motional emf", "emf = B L v", {VR("B","flux density (T)"),VR("L","length (m)"),VR("v","speed (m/s)")}, "emf", "V", FN(v[0]*v[1]*v[2])}
    }});

    // ------------------------------------------------------------------ 11
    L.push_back({"Electronics & Communications", {
        {"LED series resistor", "R = (Vs - Vf) / I", {VR("Vs","supply voltage (V)"),VR("Vf","LED forward voltage (V)"),VR("I","LED current (A)")}, "R", "ohm", FN((v[0]-v[1])/v[2])},
        {"Zener series resistor", "Rs = (Vin - Vz) / (Iz + IL)", {VR("Vin","input voltage (V)"),VR("Vz","zener voltage (V)"),VR("Iz","zener current (A)"),VR("IL","load current (A)")}, "Rs", "ohm", FN((v[0]-v[1])/(v[2]+v[3]))},
        {"BJT collector current", "Ic = beta Ib", {VR("beta","current gain"),VR("Ib","base current (A)")}, "Ic", "A", FN(v[0]*v[1])},
        {"BJT base resistor", "Rb = (Vin - Vbe) / Ib", {VR("Vin","input voltage (V)"),VR("Vbe","base-emitter drop (V)"),VR("Ib","base current (A)")}, "Rb", "ohm", FN((v[0]-v[1])/v[2])},
        {"Op-amp inverting gain", "Av = - Rf / Rin", {VR("Rf","feedback resistor"),VR("Rin","input resistor")}, "Av", "", FN(-v[0]/v[1])},
        {"Op-amp non-inverting gain", "Av = 1 + Rf / Rin", {VR("Rf","feedback resistor"),VR("Rin","ground resistor")}, "Av", "", FN(1 + v[0]/v[1])},
        {"Rectifier ripple voltage", "Vr = I / (f C)", {VR("I","load current (A)"),VR("f","ripple frequency (Hz)"),VR("C","filter capacitor (F)")}, "Vr", "V", FN(v[0]/(v[1]*v[2]))},
        {"RC filter cutoff frequency", "fc = 1 / (2 pi R C)", {VR("R","resistance (ohm)"),VR("C","capacitance (F)")}, "fc", "Hz", FN(1 / (2*PI*v[0]*v[1]))},
        {"555 astable frequency", "f = 1.44 / ((R1 + 2 R2) C)", {VR("R1","R1 (ohm)"),VR("R2","R2 (ohm)"),VR("C","capacitor (F)")}, "f", "Hz", FN(1.44 / ((v[0] + 2*v[1])*v[2]))},
        {"555 monostable pulse width", "t = 1.1 R C", {VR("R","resistance (ohm)"),VR("C","capacitance (F)")}, "t", "s", FN(1.1*v[0]*v[1])},
        {"Decibels (voltage ratio)", "dB = 20 log10(V2 / V1)", {VR("V2","output voltage"),VR("V1","input voltage")}, "dB", "dB", FN(20*log10(v[0]/v[1]))},
        {"Decibels (power ratio)", "dB = 10 log10(P2 / P1)", {VR("P2","output power"),VR("P1","input power")}, "dB", "dB", FN(10*log10(v[0]/v[1]))},
        {"Signal-to-noise ratio (dB)", "SNR = 10 log10(S / N)", {VR("S","signal power"),VR("N","noise power")}, "SNR", "dB", FN(10*log10(v[0]/v[1]))},
        {"Nyquist sampling rate", "fs >= 2 f_max", {VR("fmax","highest signal frequency (Hz)")}, "fs_min", "Hz", FN(2*v[0])},
        {"Shannon channel capacity", "C = B log2(1 + SNR)", {VR("B","bandwidth (Hz)"),VR("SNR","signal-to-noise (ratio, not dB)")}, "C", "bit/s", FN(v[0]*log2(1 + v[1]))},
        {"Wavelength of a signal", "lambda = c / f", {VR("f","frequency (Hz)")}, "lambda", "m", FN(C_LIGHT/v[0])},
        {"Free-space path loss", "FSPL = 20 log10(4 pi d f / c)", {VR("d","distance (m)"),VR("f","frequency (Hz)")}, "FSPL", "dB", FN(20*log10(4*PI*v[0]*v[1]/C_LIGHT))}
    }});

    // ------------------------------------------------------------------ 12
    L.push_back({"Waves, Optics & Modern Physics", {
        {"Wave speed", "v = f lambda", {VR("f","frequency (Hz)"),VR("lambda","wavelength (m)")}, "v", "m/s", FN(v[0]*v[1])},
        {"Wave speed on a string", "v = sqrt(T / mu)", {VR("T","tension (N)"),VR("mu","mass per length (kg/m)")}, "v", "m/s", FN(sqrt(v[0]/v[1]))},
        {"Standing wave (string/pipe)", "fn = n v / (2 L)", {VR("n","harmonic number"),VR("v","wave speed (m/s)"),VR("L","length (m)")}, "fn", "Hz", FN(v[0]*v[1] / (2*v[2]))},
        {"Doppler effect", "f' = f (v + vo) / (v - vs)", {VR("f","source frequency (Hz)"),VR("v","sound speed (m/s)"),VR("vo","observer speed toward source"),VR("vs","source speed toward observer")}, "f'", "Hz", FN(v[0]*(v[1]+v[2]) / (v[1]-v[3]))},
        {"Beat frequency", "fb = |f1 - f2|", {VR("f1","frequency 1 (Hz)"),VR("f2","frequency 2 (Hz)")}, "fb", "Hz", FN(fabs(v[0]-v[1]))},
        {"Sound intensity level", "beta = 10 log10(I / 1e-12)", {VR("I","intensity (W/m^2)")}, "beta", "dB", FN(10*log10(v[0]/1e-12))},
        {"Index of refraction", "n = c / v", {VR("v","speed in medium (m/s)")}, "n", "", FN(C_LIGHT/v[0])},
        {"Snell's law (refraction angle)", "theta2 = asin(n1 sin(theta1) / n2)", {VR("n1","index 1"),VR("theta1","incident angle (deg)"),VR("n2","index 2")}, "theta2", "deg", FN(R2D(asin(v[0]*sin(D2R(v[1]))/v[2])))},
        {"Critical angle", "theta_c = asin(n2 / n1)", {VR("n1","denser index"),VR("n2","rarer index")}, "theta_c", "deg", FN(R2D(asin(v[1]/v[0])))},
        {"Thin lens (image distance)", "1/f = 1/do + 1/di", {VR("f","focal length"),VR("do","object distance")}, "di", "", FN(1/(1/v[0] - 1/v[1]))},
        {"Thin lens (focal length)", "1/f = 1/do + 1/di", {VR("do","object distance"),VR("di","image distance")}, "f", "", FN(1/(1/v[0] + 1/v[1]))},
        {"Lens magnification", "M = - di / do", {VR("di","image distance"),VR("do","object distance")}, "M", "", FN(-v[0]/v[1])},
        {"Diffraction grating angle", "theta = asin(m lambda / d)", {VR("m","order"),VR("lambda","wavelength"),VR("d","slit spacing (same unit)")}, "theta", "deg", FN(R2D(asin(v[0]*v[1]/v[2])))},
        {"Double-slit fringe spacing", "dy = lambda L / d", {VR("lambda","wavelength (m)"),VR("L","screen distance (m)"),VR("d","slit spacing (m)")}, "dy", "m", FN(v[0]*v[1]/v[2])},
        {"Photon energy (from f)", "E = h f", {VR("f","frequency (Hz)")}, "E", "J", FN(H_PLANCK*v[0])},
        {"Photon energy (from wavelength)", "E = h c / lambda", {VR("lambda","wavelength (m)")}, "E", "J", FN(H_PLANCK*C_LIGHT/v[0])},
        {"Mass-energy equivalence", "E = m c^2", {VR("m","mass (kg)")}, "E", "J", FN(v[0]*sq(C_LIGHT))},
        {"de Broglie wavelength", "lambda = h / (m v)", {VR("m","mass (kg)"),VR("v","speed (m/s)")}, "lambda", "m", FN(H_PLANCK/(v[0]*v[1]))},
        {"Wien's displacement law", "lambda_max = 2.897771955e-3 / T", {VR("T","temperature (K)")}, "lambda_max", "m", FN(2.897771955e-3/v[0])},
        {"Radioactive decay", "N = N0 e^(-lambda t)", {VR("N0","initial amount"),VR("lambda","decay constant (1/s)"),VR("t","time (s)")}, "N", "", FN(v[0]*exp(-v[1]*v[2]))},
        {"Half-life", "t_half = ln(2) / lambda", {VR("lambda","decay constant (1/time)")}, "t_half", "", FN(log(2.0)/v[0])}
    }});

    // ------------------------------------------------------------------ 13
    L.push_back({"Chemistry & Materials", {
        {"Moles from mass", "n = m / M", {VR("m","mass (g)"),VR("M","molar mass (g/mol)")}, "n", "mol", FN(v[0]/v[1])},
        {"Molarity", "M = n / V", {VR("n","moles"),VR("V","volume (L)")}, "M", "mol/L", FN(v[0]/v[1])},
        {"Dilution (find M2)", "M1 V1 = M2 V2", {VR("M1","initial molarity"),VR("V1","initial volume"),VR("V2","final volume")}, "M2", "mol/L", FN(v[0]*v[1]/v[2])},
        {"Mass percent", "% = (m_solute / m_solution) x 100", {VR("m_solute","solute mass"),VR("m_solution","solution mass")}, "percent", "%", FN(v[0]/v[1]*100)},
        {"Combined gas law (find P2)", "P1 V1 / T1 = P2 V2 / T2", {VR("P1","initial pressure"),VR("V1","initial volume"),VR("T1","initial temp. (K)"),VR("V2","final volume"),VR("T2","final temp. (K)")}, "P2", "", FN(v[0]*v[1]*v[4] / (v[2]*v[3]))},
        {"Gas density", "rho = P M / (R T)", {VR("P","pressure (Pa)"),VR("M","molar mass (kg/mol)"),VR("T","temperature (K)")}, "rho", "kg/m^3", FN(v[0]*v[1] / (R_GAS*v[2]))},
        {"pH from [H+]", "pH = -log10[H+]", {VR("H","hydrogen ion conc. (mol/L)")}, "pH", "", FN(-log10(v[0]))},
        {"[H+] from pH", "[H+] = 10^(-pH)", {VR("pH","pH value")}, "[H+]", "mol/L", FN(pow(10.0, -v[0]))},
        {"pH from pOH", "pH = 14 - pOH", {VR("pOH","pOH value")}, "pH", "", FN(14 - v[0])},
        {"Henderson-Hasselbalch", "pH = pKa + log10([A-] / [HA])", {VR("pKa","pKa"),VR("A","[A-] conc."),VR("HA","[HA] conc.")}, "pH", "", FN(v[0] + log10(v[1]/v[2]))},
        {"Percent yield", "% yield = (actual / theoretical) x 100", {VR("actual","actual yield"),VR("theoretical","theoretical yield")}, "yield", "%", FN(v[0]/v[1]*100)},
        {"Percent error", "% error = |exp - true| / true x 100", {VR("exp","experimental value"),VR("true","true value")}, "error", "%", FN(fabs(v[0]-v[1])/fabs(v[1])*100)},
        {"Gibbs free energy", "dG = dH - T dS", {VR("dH","enthalpy change (J)"),VR("T","temperature (K)"),VR("dS","entropy change (J/K)")}, "dG", "J", FN(v[0] - v[1]*v[2])},
        {"Arrhenius equation", "k = A e^(-Ea / (R T))", {VR("A","pre-exponential factor"),VR("Ea","activation energy (J/mol)"),VR("T","temperature (K)")}, "k", "", FN(v[0]*exp(-v[1]/(R_GAS*v[2])))},
        {"First-order half-life", "t_half = ln(2) / k", {VR("k","rate constant (1/time)")}, "t_half", "", FN(log(2.0)/v[0])},
        {"Faraday's law of electrolysis", "m = M I t / (n F)", {VR("M","molar mass (g/mol)"),VR("I","current (A)"),VR("t","time (s)"),VR("n","electrons transferred")}, "m", "g", FN(v[0]*v[1]*v[2] / (v[3]*FARADAY))},
        {"Nernst equation", "E = E0 - (R T / (n F)) ln(Q)", {VR("E0","standard potential (V)"),VR("T","temperature (K)"),VR("n","electrons transferred"),VR("Q","reaction quotient")}, "E", "V", FN(v[0] - (R_GAS*v[1]/(v[2]*FARADAY))*log(v[3]))},
        {"Beer-Lambert law", "A = eps l c", {VR("eps","molar absorptivity"),VR("l","path length (cm)"),VR("c","concentration (mol/L)")}, "A", "", FN(v[0]*v[1]*v[2])}
    }});

    // ------------------------------------------------------------------ 14
    L.push_back({"Statistics, Probability & Reliability", {
        {"z-score", "z = (x - mu) / sigma", {VR("x","value"),VR("mu","mean"),VR("sigma","standard deviation")}, "z", "", FN((v[0]-v[1])/v[2])},
        {"Standard error of the mean", "SE = s / sqrt(n)", {VR("s","standard deviation"),VR("n","sample size")}, "SE", "", FN(v[0]/sqrt(v[1]))},
        {"Coefficient of variation", "CV = (s / mean) x 100", {VR("s","standard deviation"),VR("mean","mean")}, "CV", "%", FN(v[0]/v[1]*100)},
        {"Sample std. dev. (from sums)", "s = sqrt((sum(x^2) - n mean^2) / (n - 1))", {VR("sum_x2","sum of x squared"),VR("n","sample size"),VR("mean","mean")}, "s", "", FN(sqrt((v[0] - v[1]*sq(v[2])) / (v[1]-1)))},
        {"Margin of error", "E = z sigma / sqrt(n)", {VR("z","z critical value"),VR("sigma","std. deviation"),VR("n","sample size")}, "E", "", FN(v[0]*v[1]/sqrt(v[2]))},
        {"Required sample size", "n = (z sigma / E)^2", {VR("z","z critical value"),VR("sigma","std. deviation"),VR("E","margin of error")}, "n", "", FN(sq(v[0]*v[1]/v[2]))},
        {"Normal distribution PDF", "f(x) = e^(-(x-mu)^2 / (2 sigma^2)) / (sigma sqrt(2 pi))", {VR("x","value"),VR("mu","mean"),VR("sigma","std. deviation")}, "f(x)", "", FN(exp(-sq(v[0]-v[1])/(2*sq(v[2]))) / (v[2]*sqrt(2*PI)))},
        {"Combinations", "nCr = n! / (r! (n - r)!)", {VR("n","total items"),VR("r","items chosen")}, "nCr", "", FN(nCr(v[0], v[1]))},
        {"Permutations", "nPr = n! / (n - r)!", {VR("n","total items"),VR("r","items chosen")}, "nPr", "", FN(nPr(v[0], v[1]))},
        {"Binomial probability", "P(k) = nCk p^k (1 - p)^(n - k)", {VR("n","trials"),VR("k","successes"),VR("p","success probability")}, "P(k)", "", FN(nCr(v[0],v[1])*pow(v[2],v[1])*pow(1-v[2],v[0]-v[1]))},
        {"Binomial mean", "mu = n p", {VR("n","trials"),VR("p","success probability")}, "mu", "", FN(v[0]*v[1])},
        {"Binomial variance", "var = n p (1 - p)", {VR("n","trials"),VR("p","success probability")}, "var", "", FN(v[0]*v[1]*(1-v[1]))},
        {"Poisson probability", "P(k) = lambda^k e^(-lambda) / k!", {VR("lambda","average rate"),VR("k","occurrences")}, "P(k)", "", FN(pow(v[0],v[1])*exp(-v[0])/tgamma(v[1]+1))},
        {"Exponential distribution CDF", "P(X <= x) = 1 - e^(-lambda x)", {VR("lambda","rate"),VR("x","value")}, "P", "", FN(1 - exp(-v[0]*v[1]))},
        {"Linear regression slope", "b = (n Sxy - Sx Sy) / (n Sx2 - Sx^2)", {VR("n","points"),VR("Sxy","sum of x*y"),VR("Sx","sum of x"),VR("Sy","sum of y"),VR("Sx2","sum of x squared")}, "b", "", FN((v[0]*v[1] - v[2]*v[3]) / (v[0]*v[4] - sq(v[2])))},
        {"Reliability (exponential)", "R(t) = e^(-t / MTBF)", {VR("t","operating time"),VR("MTBF","mean time between failures")}, "R(t)", "", FN(exp(-v[0]/v[1]))},
        {"Availability", "A = MTBF / (MTBF + MTTR)", {VR("MTBF","mean time between failures"),VR("MTTR","mean time to repair")}, "A", "", FN(v[0]/(v[0]+v[1]))}
    }});

    // ------------------------------------------------------------------ 15
    L.push_back({"Engineering Economics", {
        {"Simple interest", "I = P r t", {VR("P","principal"),VR("r","rate per period (%)"),VR("t","number of periods")}, "I", "", FN(v[0]*v[1]/100*v[2])},
        {"Compound amount (future worth)", "F = P (1 + i)^n", {VR("P","present amount"),VR("i","interest per period (%)"),VR("n","periods")}, "F", "", FN(v[0]*pw(v[1], v[2]))},
        {"Present worth", "P = F / (1 + i)^n", {VR("F","future amount"),VR("i","interest per period (%)"),VR("n","periods")}, "P", "", FN(v[0]/pw(v[1], v[2]))},
        {"Continuous compounding", "F = P e^(r t)", {VR("P","principal"),VR("r","annual rate (%)"),VR("t","years")}, "F", "", FN(v[0]*exp(v[1]/100*v[2]))},
        {"Effective annual rate", "i_eff = (1 + r/m)^m - 1", {VR("r","nominal annual rate (%)"),VR("m","compounding periods per year")}, "i_eff", "%", FN((pow(1 + v[0]/100/v[1], v[1]) - 1)*100)},
        {"Real interest rate", "i_real = (1 + i) / (1 + f) - 1", {VR("i","nominal rate (%)"),VR("f","inflation rate (%)")}, "i_real", "%", FN(((1 + v[0]/100)/(1 + v[1]/100) - 1)*100)},
        {"Annuity future value", "F = A ((1 + i)^n - 1) / i", {VR("A","payment per period"),VR("i","interest per period (%)"),VR("n","periods")}, "F", "", FN(v[0]*(pw(v[1],v[2]) - 1)/(v[1]/100))},
        {"Annuity present value", "P = A (1 - (1 + i)^-n) / i", {VR("A","payment per period"),VR("i","interest per period (%)"),VR("n","periods")}, "P", "", FN(v[0]*(1 - pw(v[1], -v[2]))/(v[1]/100))},
        {"Capital recovery (loan payment)", "A = P i (1 + i)^n / ((1 + i)^n - 1)", {VR("P","present amount / loan"),VR("i","interest per period (%)"),VR("n","periods")}, "A", "", FN(v[0]*(v[1]/100)*pw(v[1],v[2]) / (pw(v[1],v[2]) - 1))},
        {"Sinking fund payment", "A = F i / ((1 + i)^n - 1)", {VR("F","future amount"),VR("i","interest per period (%)"),VR("n","periods")}, "A", "", FN(v[0]*(v[1]/100) / (pw(v[1],v[2]) - 1))},
        {"Straight-line depreciation", "D = (C - S) / n", {VR("C","first cost"),VR("S","salvage value"),VR("n","life (years)")}, "D", "per year", FN((v[0]-v[1])/v[2])},
        {"Double-declining depreciation", "D = book value x 2 / n", {VR("BV","book value at start of year"),VR("n","life (years)")}, "D", "", FN(v[0]*2/v[1])},
        {"Break-even quantity", "Q = Fixed cost / (Price - Variable cost)", {VR("FC","fixed cost"),VR("P","price per unit"),VR("VC","variable cost per unit")}, "Q", "units", FN(v[0]/(v[1]-v[2]))},
        {"Return on investment", "ROI = (gain - cost) / cost x 100", {VR("gain","total gain"),VR("cost","investment cost")}, "ROI", "%", FN((v[0]-v[1])/v[1]*100)},
        {"Payback period", "t = investment / annual cash flow", {VR("I","investment"),VR("CF","annual cash flow")}, "t", "years", FN(v[0]/v[1])},
        {"Benefit-cost ratio", "B/C = benefits / costs", {VR("B","equivalent benefits"),VR("C","equivalent costs")}, "B/C", "", FN(v[0]/v[1])},
        {"Rule of 72 (doubling time)", "years = 72 / rate(%)", {VR("rate","annual rate (%)")}, "years", "", FN(72/v[0])}
    }});

    // ------------------------------------------------------------------ 16
    L.push_back({"Civil & Surveying", {
        {"Grade (slope) in percent", "grade = (rise / run) x 100", {VR("rise","vertical rise"),VR("run","horizontal run")}, "grade", "%", FN(v[0]/v[1]*100)},
        {"Horizontal distance from slope", "H = S cos(theta)", {VR("S","slope distance"),VR("theta","vertical angle (deg)")}, "H", "", FN(v[0]*cos(D2R(v[1])))},
        {"Vertical difference from slope", "V = S sin(theta)", {VR("S","slope distance"),VR("theta","vertical angle (deg)")}, "V", "", FN(v[0]*sin(D2R(v[1])))},
        {"Curve radius (arc definition)", "R = 5729.578 / D", {VR("D","degree of curve (deg)")}, "R", "m", FN(5729.578/v[0])},
        {"Curve length", "L = R Delta pi / 180", {VR("R","radius (m)"),VR("Delta","deflection angle (deg)")}, "L", "m", FN(v[0]*D2R(v[1]))},
        {"Curve tangent length", "T = R tan(Delta / 2)", {VR("R","radius (m)"),VR("Delta","deflection angle (deg)")}, "T", "m", FN(v[0]*tan(D2R(v[1])/2))},
        {"Curve long chord", "LC = 2 R sin(Delta / 2)", {VR("R","radius (m)"),VR("Delta","deflection angle (deg)")}, "LC", "m", FN(2*v[0]*sin(D2R(v[1])/2))},
        {"Curve external distance", "E = R (sec(Delta / 2) - 1)", {VR("R","radius (m)"),VR("Delta","deflection angle (deg)")}, "E", "m", FN(v[0]*(1/cos(D2R(v[1])/2) - 1))},
        {"Curve middle ordinate", "M = R (1 - cos(Delta / 2))", {VR("R","radius (m)"),VR("Delta","deflection angle (deg)")}, "M", "m", FN(v[0]*(1 - cos(D2R(v[1])/2)))},
        {"Stopping sight distance", "d = 0.278 V t + V^2 / (254 f)", {VR("V","speed (km/h)"),VR("t","reaction time (s)"),VR("f","friction coefficient")}, "d", "m", FN(0.278*v[0]*v[1] + sq(v[0])/(254*v[2]))},
        {"Rational method (peak runoff)", "Q = C i A / 360", {VR("C","runoff coefficient"),VR("i","rainfall intensity (mm/h)"),VR("A","area (hectares)")}, "Q", "m^3/s", FN(v[0]*v[1]*v[2]/360)},
        {"Darcy's law (seepage)", "Q = k i A", {VR("k","permeability (m/s)"),VR("i","hydraulic gradient"),VR("A","area (m^2)")}, "Q", "m^3/s", FN(v[0]*v[1]*v[2])},
        {"Rankine active earth coeff.", "Ka = (1 - sin(phi)) / (1 + sin(phi))", {VR("phi","friction angle (deg)")}, "Ka", "", FN((1 - sin(D2R(v[0])))/(1 + sin(D2R(v[0]))))},
        {"Active earth pressure", "Pa = Ka gamma H", {VR("Ka","active coefficient"),VR("gamma","soil unit weight"),VR("H","wall height")}, "Pa", "", FN(v[0]*v[1]*v[2])},
        {"Water-cement ratio", "w/c = water / cement", {VR("water","water mass"),VR("cement","cement mass")}, "w/c", "", FN(v[0]/v[1])}
    }});

    // ------------------------------------------------------------------ 17
    L.push_back({"Computer & Digital Engineering", {
        {"Bits needed for N values", "n = ceil(log2(N))", {VR("N","number of distinct values")}, "n", "bits", FN(ceil(log2(v[0])))},
        {"Number of addresses", "locations = 2^n", {VR("n","address bits")}, "locations", "", FN(pow(2.0, v[0]))},
        {"Maximum unsigned value", "max = 2^n - 1", {VR("n","number of bits")}, "max", "", FN(pow(2.0, v[0]) - 1)},
        {"Two's complement maximum", "max = 2^(n-1) - 1", {VR("n","number of bits")}, "max", "", FN(pow(2.0, v[0]-1) - 1)},
        {"Two's complement minimum", "min = - 2^(n-1)", {VR("n","number of bits")}, "min", "", FN(-pow(2.0, v[0]-1))},
        {"Memory capacity", "bytes = 2^n x w / 8", {VR("n","address bits"),VR("w","word width (bits)")}, "capacity", "bytes", FN(pow(2.0, v[0])*v[1]/8)},
        {"ADC resolution (1 LSB)", "LSB = Vref / 2^n", {VR("Vref","reference voltage (V)"),VR("n","ADC bits")}, "LSB", "V", FN(v[0]/pow(2.0, v[1]))},
        {"DAC output voltage", "Vout = Vref x code / 2^n", {VR("Vref","reference voltage (V)"),VR("code","digital code"),VR("n","DAC bits")}, "Vout", "V", FN(v[0]*v[1]/pow(2.0, v[2]))},
        {"Clock period", "T = 1 / f", {VR("f","clock frequency (Hz)")}, "T", "s", FN(1/v[0])},
        {"CPU execution time", "T = IC x CPI / f", {VR("IC","instruction count"),VR("CPI","cycles per instruction"),VR("f","clock frequency (Hz)")}, "T", "s", FN(v[0]*v[1]/v[2])},
        {"MIPS rating", "MIPS = f / (CPI x 10^6)", {VR("f","clock frequency (Hz)"),VR("CPI","cycles per instruction")}, "MIPS", "", FN(v[0]/(v[1]*1e6))},
        {"Amdahl's law (speedup)", "S = 1 / ((1 - p) + p / s)", {VR("p","fraction improved (0-1)"),VR("s","speedup of that part")}, "S", "x", FN(1/((1 - v[0]) + v[0]/v[1]))},
        {"Average memory access time", "AMAT = hit time + miss rate x miss penalty", {VR("hit","hit time"),VR("miss","miss rate (0-1)"),VR("penalty","miss penalty")}, "AMAT", "", FN(v[0] + v[1]*v[2])},
        {"Data transfer time", "t = size / rate", {VR("size","data size (bits)"),VR("rate","data rate (bits/s)")}, "t", "s", FN(v[0]/v[1])},
        {"CMOS dynamic power", "P = alpha C V^2 f", {VR("alpha","activity factor"),VR("C","load capacitance (F)"),VR("V","supply voltage (V)"),VR("f","frequency (Hz)")}, "P", "W", FN(v[0]*v[1]*sq(v[2])*v[3])},
        {"De Morgan's law 1 (ref)", "(A . B)' = A' + B'", {}, "", "", nullptr},
        {"De Morgan's law 2 (ref)", "(A + B)' = A' . B'", {}, "", "", nullptr},
        {"Boolean identities (ref)", "A + A' = 1;  A . A' = 0;  A + A = A;  A . A = A;  A + 1 = 1;  A . 0 = 0", {}, "", "", nullptr},
        {"Absorption laws (ref)", "A + A.B = A;  A . (A + B) = A", {}, "", "", nullptr},
        {"XOR expression (ref)", "A xor B = A . B' + A' . B", {}, "", "", nullptr},
        {"Hamming code check bits (ref)", "2^r >= m + r + 1  (m data bits, r check bits)", {}, "", "", nullptr}
    }});

    return L;
}

// Library is built once and reused
const vector<Category>& library() {
    static const vector<Category> lib = buildLibrary();
    return lib;
}

// ============================================================================
//  CONSTANTS TABLE
// ============================================================================
struct ConstEntry { const char* name; const char* symbol; const char* value; const char* unit; };

const ConstEntry CONSTANTS[] = {
    {"Standard gravity",            "g",        "9.80665",        "m/s^2"},
    {"Gravitational constant",      "G",        "6.67430e-11",    "N*m^2/kg^2"},
    {"Speed of light",              "c",        "2.99792458e8",   "m/s"},
    {"Planck constant",             "h",        "6.62607015e-34", "J*s"},
    {"Boltzmann constant",          "k_B",      "1.380649e-23",   "J/K"},
    {"Avogadro constant",           "N_A",      "6.02214076e23",  "1/mol"},
    {"Universal gas constant",      "R",        "8.314462618",    "J/(mol*K)"},
    {"Elementary charge",           "e",        "1.602176634e-19","C"},
    {"Electron mass",               "m_e",      "9.1093837015e-31","kg"},
    {"Proton mass",                 "m_p",      "1.67262192369e-27","kg"},
    {"Vacuum permittivity",         "eps0",     "8.8541878128e-12","F/m"},
    {"Vacuum permeability",         "mu0",      "1.25663706212e-6","H/m"},
    {"Coulomb constant",            "k_e",      "8.9875517923e9", "N*m^2/C^2"},
    {"Stefan-Boltzmann constant",   "sigma",    "5.670374419e-8", "W/(m^2*K^4)"},
    {"Faraday constant",            "F",        "96485.33212",    "C/mol"},
    {"Standard atmosphere",         "atm",      "101325",         "Pa"},
    {"Absolute zero",               "0 K",      "-273.15",        "deg C"},
    {"Water density (4 C)",         "rho_w",    "1000",           "kg/m^3"},
    {"Air density (15 C, sea level)","rho_air", "1.225",          "kg/m^3"},
    {"Specific heat of water",      "c_w",      "4186",           "J/(kg*K)"},
    {"Specific gas constant of air","R_air",    "287.05",         "J/(kg*K)"},
    {"Heat capacity ratio of air",  "gamma",    "1.4",            ""},
    {"Speed of sound in air (20 C)","a",        "343",            "m/s"},
    {"Earth mean radius",           "R_E",      "6.371e6",        "m"},
    {"Earth mass",                  "M_E",      "5.972e24",       "kg"},
    {"Steel: Young's modulus",      "E_steel",  "200e9",          "Pa"},
    {"Steel: density",              "rho_steel","7850",           "kg/m^3"},
    {"Aluminum: Young's modulus",   "E_Al",     "69e9",           "Pa"},
    {"Aluminum: density",           "rho_Al",   "2700",           "kg/m^3"},
    {"Copper: Young's modulus",     "E_Cu",     "117e9",          "Pa"},
    {"Copper: resistivity (20 C)",  "rho_Cu",   "1.68e-8",        "ohm*m"},
    {"Copper: density",             "rho_Cu",   "8960",           "kg/m^3"},
    {"Concrete: Young's modulus",   "E_conc",   "30e9",           "Pa"},
    {"Concrete: density",           "rho_conc", "2400",           "kg/m^3"}
};

// ============================================================================
//  INPUT / OUTPUT HELPERS
// ============================================================================

// SPREADSHEET: Reads an integer between lo and hi (inclusive)
bool readInt(const string& prompt, int lo, int hi, int& out) {
    cout << prompt;
    if (!(cin >> out)) {
        cin.clear();
        cin.ignore(numeric_limits<streamsize>::max(), '\n');
        cout << "Invalid input.\n";
        return false;
    }
    cin.ignore(numeric_limits<streamsize>::max(), '\n');
    if (out < lo || out > hi) {
        cout << "Choice out of range.\n";
        return false;
    }
    return true;
}

// SPREADSHEET: Reads a real number
bool readDouble(const string& prompt, double& out) {
    cout << prompt;
    if (!(cin >> out)) {
        cin.clear();
        cin.ignore(numeric_limits<streamsize>::max(), '\n');
        cout << "Invalid number.\n";
        return false;
    }
    cin.ignore(numeric_limits<streamsize>::max(), '\n');
    return true;
}

// SPREADSHEET: Formats a result (scientific for very big/small values)
string formatNumber(double v) {
    ostringstream os;
    double a = fabs(v);
    if (a != 0.0 && (a >= 1e9 || a < 1e-4)) {
        os << scientific << setprecision(6) << v;
        return os.str();
    }
    os << fixed << setprecision(6) << v;
    string s = os.str();
    if (s.find('.') != string::npos) {
        while (s.back() == '0') s.pop_back();
        if (s.back() == '.') s.pop_back();
    }
    return s;
}

string toLower(string s) {
    transform(s.begin(), s.end(), s.begin(),
              [](unsigned char c) { return static_cast<char>(tolower(c)); });
    return s;
}

void waitForEnter() {
    cout << "\nPress ENTER to continue...";
    string dummy;
    getline(cin, dummy);
}

// SPREADSHEET: Quotes a text for CSV (doubles any quotation marks)
string csvQuote(const string& s) {
    string o = "\"";
    for (char c : s) {
        if (c == '"') o += "\"\"";
        else o += c;
    }
    o += "\"";
    return o;
}

// ============================================================================
//  SHEET DISPLAY
// ============================================================================

// SPREADSHEET: Prints one category as an aligned table
void printCategoryTable(const Category& cat) {
    cout << "\n=== " << cat.name << " ===\n";
    cout << left << setw(5) << " No." << "| " << setw(38) << "Formula" << "| Expression\n";
    cout << string(5, '-') << "+" << string(40, '-') << "+" << string(45, '-') << "\n";
    for (size_t i = 0; i < cat.items.size(); ++i) {
        const Formula& f = cat.items[i];
        cout << right << setw(4) << (i + 1) << " " << left << "| "
             << setw(38) << f.name << "| " << f.expr << "\n";
    }
    cout << right;
}

// SPREADSHEET: Shows a formula, asks for its inputs, and calculates the answer
void useFormula(const Formula& f) {
    cout << "\n--- " << f.name << " ---\n";
    cout << "Formula : " << f.expr << "\n";
    if (f.fn == nullptr) {
        cout << "(Reference formula - nothing to calculate.)\n";
        return;
    }

    cout << "Enter the values:\n";
    vector<double> in(f.in.size(), 0.0);
    for (size_t i = 0; i < f.in.size(); ++i) {
        string prompt = "  " + string(f.in[i].sym) + " = [" + f.in[i].desc + "] : ";
        if (!readDouble(prompt, in[i])) return;
    }

    double r = f.fn(in.data());
    if (!isfinite(r)) {
        cout << "Result  : Undefined - check your inputs (division by zero or invalid value).\n";
        return;
    }
    cout << "Result  : " << f.out << " = " << formatNumber(r);
    if (f.outUnit[0] != '\0') cout << " " << f.outUnit;
    cout << "\n";
}

// SPREADSHEET: Lets the user pick formulas from one category
void browseCategory(const Category& cat) {
    while (true) {
        printCategoryTable(cat);
        int n = static_cast<int>(cat.items.size());
        int pick = 0;
        if (!readInt("\nFormula number to use (0 = back): ", 0, n, pick)) continue;
        if (pick == 0) return;
        useFormula(cat.items[pick - 1]);
    }
}

// SPREADSHEET: Category list
void browseMenu() {
    const vector<Category>& lib = library();
    int n = static_cast<int>(lib.size());
    while (true) {
        cout << "\n--- FORMULA CATEGORIES ---\n";
        for (int i = 0; i < n; ++i) {
            cout << right << "[" << setw(2) << (i + 1) << "] " << left << setw(44)
                 << lib[i].name << "(" << lib[i].items.size() << " formulas)\n";
        }
        cout << right << "[ 0] Back\n";
        int pick = 0;
        if (!readInt("Category: ", 0, n, pick)) continue;
        if (pick == 0) return;
        browseCategory(lib[pick - 1]);
    }
}

// SPREADSHEET: Keyword search across names, expressions and categories
void searchMenu() {
    const vector<Category>& lib = library();
    cout << "\n--- SEARCH FORMULAS ---\n";
    cout << "Keyword (e.g. power, beam, resistor, pressure): ";
    string key;
    getline(cin, key);
    key = toLower(key);
    if (key.empty()) return;

    vector<pair<int, int> > hits;
    for (size_t c = 0; c < lib.size(); ++c) {
        for (size_t i = 0; i < lib[c].items.size(); ++i) {
            const Formula& f = lib[c].items[i];
            string hay = toLower(string(f.name) + " " + f.expr + " " + lib[c].name);
            if (hay.find(key) != string::npos) hits.push_back(make_pair(static_cast<int>(c), static_cast<int>(i)));
        }
    }
    if (hits.empty()) {
        cout << "No formulas found for \"" << key << "\".\n";
        return;
    }

    while (true) {
        cout << "\nFound " << hits.size() << " formula(s):\n";
        for (size_t h = 0; h < hits.size(); ++h) {
            const Category& cat = lib[hits[h].first];
            const Formula& f = cat.items[hits[h].second];
            cout << right << setw(3) << (h + 1) << ". " << left << setw(38) << f.name
                 << "| " << f.expr << "   [" << cat.name << "]\n";
        }
        cout << right;
        int pick = 0;
        if (!readInt("\nNumber to use (0 = back): ", 0, static_cast<int>(hits.size()), pick)) continue;
        if (pick == 0) return;
        useFormula(lib[hits[pick - 1].first].items[hits[pick - 1].second]);
    }
}

// SPREADSHEET: Prints the whole sheet, one category at a time
void viewCompleteSheet() {
    const vector<Category>& lib = library();
    for (size_t c = 0; c < lib.size(); ++c) {
        printCategoryTable(lib[c]);
        if (c + 1 < lib.size()) waitForEnter();
    }
}

// SPREADSHEET: Prints the constants and material-property table
void constantsMenu() {
    cout << "\n=== PHYSICAL CONSTANTS & MATERIAL PROPERTIES ===\n";
    cout << left << setw(32) << "Name" << setw(11) << "Symbol" << setw(19) << "Value" << "Unit\n";
    cout << string(75, '-') << "\n";
    for (const ConstEntry& c : CONSTANTS) {
        cout << setw(32) << c.name << setw(11) << c.symbol << setw(19) << c.value << c.unit << "\n";
    }
    cout << right;
}

// SPREADSHEET: Saves the whole formula sheet to data/formula_sheet.csv
void exportCsv() {
    const vector<Category>& lib = library();
    fs::create_directories("data");
    ofstream out("data/formula_sheet.csv");
    if (!out) {
        cout << "[FORMULA SHEET] Could not write data/formula_sheet.csv\n";
        return;
    }
    out << "Category,No,Formula,Expression,Inputs,Output\n";
    int total = 0;
    for (const Category& cat : lib) {
        for (size_t i = 0; i < cat.items.size(); ++i) {
            const Formula& f = cat.items[i];
            string inputs;
            for (size_t k = 0; k < f.in.size(); ++k) {
                if (k) inputs += "; ";
                inputs += string(f.in[k].sym) + " (" + f.in[k].desc + ")";
            }
            string output = (f.fn == nullptr) ? "reference only"
                                              : string(f.out) + (f.outUnit[0] ? string(" [") + f.outUnit + "]" : "");
            out << csvQuote(cat.name) << "," << (i + 1) << "," << csvQuote(f.name) << ","
                << csvQuote(f.expr) << "," << csvQuote(inputs) << "," << csvQuote(output) << "\n";
            ++total;
        }
    }
    cout << "[FORMULA SHEET] Saved " << total << " formulas to data/formula_sheet.csv\n";
}

int totalFormulas() {
    int n = 0;
    for (const Category& c : library()) n += static_cast<int>(c.items.size());
    return n;
}

} // namespace

// SPREADSHEET: Main interactive loop (called from the dashboard)
void runSpreadsheetModule() {
    int choice = -1;
    while (choice != 0) {
        cout << "\n========================================\n";
        cout << "   ENGINEERING FORMULA SHEET\n";
        cout << "   " << totalFormulas() << " formulas in " << library().size() << " categories\n";
        cout << "========================================\n";
        cout << "[1] Browse formulas by category\n";
        cout << "[2] Search formulas by keyword\n";
        cout << "[3] View the complete formula sheet\n";
        cout << "[4] Constants & material properties\n";
        cout << "[5] Export formula sheet to CSV (data/formula_sheet.csv)\n";
        cout << "[0] Back to Dashboard\n";
        cout << "Choice: ";

        if (!(cin >> choice)) {
            cin.clear();
            cin.ignore(numeric_limits<streamsize>::max(), '\n');
            choice = -1;
            continue;
        }
        cin.ignore(numeric_limits<streamsize>::max(), '\n');

        switch (choice) {
            case 1: browseMenu(); break;
            case 2: searchMenu(); break;
            case 3: viewCompleteSheet(); break;
            case 4: constantsMenu(); break;
            case 5: exportCsv(); break;
            case 0: break;
            default: cout << "Invalid choice.\n"; break;
        }
    }
}