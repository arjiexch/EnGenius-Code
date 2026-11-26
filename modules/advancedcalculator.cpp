#include "advancedcalculator.hpp"   // Declares runEngineeringCalculator()
#include <algorithm>// Provides sort for median calculation
#include <cctype>   // Provides isalpha, isdigit, isspace, tolower for the expression parser
#include <cmath>    // Provides sin, cos, tan, sqrt, pow, fabs, log, exp, etc.
#include <complex>  // Provides complex<double> for complex number arithmetic
#include <cstdlib>  // Provides strtod, rand, srand
#include <ctime>    // Provides time for seeding rand
#include <iomanip>  // Provides fixed, setprecision, setw, and right formatting
#include <iostream> // Provides cin and cout for console I/O
#include <limits>   // Provides numeric_limits
#include <sstream>  // Provides istringstream / ostringstream for parsing and formatting
#include <stdexcept>// Provides runtime_error for calculator errors
#include <string>   // Provides string
#include <vector>   // Provides vector for statistics arrays and function arguments

using namespace std;

namespace {

constexpr double PI = 3.14159265358979323846;
constexpr double E_CONST = 2.71828182845904523536;

// Saves cout formatting on entry and restores it on exit so we never leak
// fixed/setprecision settings into the rest of the program.
struct FormatGuard {
    ios_base::fmtflags savedFlags;
    streamsize savedPrecision;
    FormatGuard() : savedFlags(cout.flags()), savedPrecision(cout.precision()) {}
    ~FormatGuard() {
        cout.flags(savedFlags);
        cout.precision(savedPrecision);
    }
};

// Prints a prompt and reads one non-blank line. Returns false only on end-of-input.
// Blank lines (including a leftover newline from the dashboard) are skipped.
bool promptLine(const string& prompt, string& line) {
    while (true) {
        cout << prompt;
        if (!getline(cin, line)) {
            return false;
        }
        if (line.find_first_not_of(" \t\r") != string::npos) {
            return true;
        }
    }
}

int readChoice(const string& prompt) {
    string line;
    if (!promptLine(prompt, line)) {
        return 0;
    }
    istringstream in(line);
    int value = 0;
    string extra;
    if (!(in >> value) || (in >> extra)) {
        return -1;
    }
    return value;
}

bool readNumbers(const string& prompt, size_t count, vector<double>& out) {
    string line;
    if (!promptLine(prompt, line)) {
        return false;
    }
    istringstream in(line);
    out.clear();
    double x = 0.0;
    while (out.size() < count && (in >> x)) {
        out.push_back(x);
    }
    string extra;
    if (out.size() != count || (in >> extra)) {
        cout << "Invalid input: please enter exactly " << count
             << (count == 1 ? " number.\n" : " numbers separated by spaces.\n");
        return false;
    }
    return true;
}

string fx(double v, int precision = 4) {
    ostringstream out;
    out << fixed << setprecision(precision) << v;
    string s = out.str();
    if (!s.empty() && s[0] == '-' && s.find_first_not_of("-0.") == string::npos) {
        s.erase(0, 1);
    }
    return s;
}

string complexStr(const complex<double>& z) {
    string imag = fx(fabs(z.imag()));
    return fx(z.real()) + ((z.imag() < 0 && imag != "0.0000") ? " - " : " + ") + imag + "i";
}

double degToRad(double deg) {
    return deg * (PI / 180.0);
}

// ============================================================================
// UNIT CONVERSIONS
// ============================================================================

// One unit: display name and its size expressed in the category's base unit
// (e.g. for length the base unit is the meter, so "km" has factor 1000).
struct UnitDef {
    const char* name;
    double factor;
};

// One category of units. Temperature is special (offsets, not just factors).
struct UnitCat {
    const char* title;
    const UnitDef* units;
    int count;
    bool isTemperature;
};

// ---------- Length (base: meter) ----------
const UnitDef LENGTH_UNITS[] = {
    {"Micrometer (um)",      1e-6},
    {"Millimeter (mm)",      1e-3},
    {"Centimeter (cm)",      1e-2},
    {"Meter (m)",            1.0},
    {"Kilometer (km)",       1000.0},
    {"Inch (in)",            0.0254},
    {"Foot (ft)",            0.3048},
    {"Yard (yd)",            0.9144},
    {"Mile (mi)",            1609.344},
    {"Nautical mile (nmi)",  1852.0}
};

// ---------- Mass (base: kilogram) ----------
const UnitDef MASS_UNITS[] = {
    {"Milligram (mg)",       1e-6},
    {"Gram (g)",             1e-3},
    {"Kilogram (kg)",        1.0},
    {"Metric tonne (t)",     1000.0},
    {"Ounce (oz)",           0.028349523125},
    {"Pound (lb)",           0.45359237},
    {"Stone (st)",           6.35029318},
    {"US short ton",         907.18474},
    {"UK long ton",          1016.0469088}
};

// ---------- Temperature (handled through Celsius) ----------
const UnitDef TEMP_UNITS[] = {
    {"Celsius (C)",          1.0},
    {"Fahrenheit (F)",       1.0},
    {"Kelvin (K)",           1.0},
    {"Rankine (R)",          1.0}
};

// ---------- Volume (base: cubic meter) ----------
const UnitDef VOLUME_UNITS[] = {
    {"Milliliter (mL)",          1e-6},
    {"Liter (L)",                1e-3},
    {"Cubic centimeter (cm3)",   1e-6},
    {"Cubic meter (m3)",         1.0},
    {"Cubic inch (in3)",         1.6387064e-5},
    {"Cubic foot (ft3)",         0.028316846592},
    {"US teaspoon (tsp)",        4.92892159375e-6},
    {"US tablespoon (tbsp)",     1.478676478125e-5},
    {"US fluid ounce (fl oz)",   2.95735295625e-5},
    {"US cup",                   2.365882365e-4},
    {"US pint (pt)",             4.73176473e-4},
    {"US quart (qt)",            9.46352946e-4},
    {"US gallon (gal)",          3.785411784e-3},
    {"UK (imperial) gallon",     4.54609e-3}
};

// ---------- Pressure (base: pascal) ----------
const UnitDef PRESSURE_UNITS[] = {
    {"Pascal (Pa)",              1.0},
    {"Kilopascal (kPa)",         1000.0},
    {"Megapascal (MPa)",         1e6},
    {"Bar",                      1e5},
    {"Millibar (mbar)",          100.0},
    {"Atmosphere (atm)",         101325.0},
    {"PSI (lbf/in2)",            6894.757293168},
    {"Torr",                     101325.0 / 760.0},
    {"mmHg",                     133.322387415},
    {"inHg",                     3386.389}
};

// ---------- Energy (base: joule) ----------
const UnitDef ENERGY_UNITS[] = {
    {"Joule (J)",                1.0},
    {"Kilojoule (kJ)",           1000.0},
    {"Megajoule (MJ)",           1e6},
    {"Calorie (cal)",            4.184},
    {"Kilocalorie (kcal)",       4184.0},
    {"Watt-hour (Wh)",           3600.0},
    {"Kilowatt-hour (kWh)",      3.6e6},
    {"BTU",                      1055.05585262},
    {"Foot-pound (ft-lbf)",      1.3558179483314004},
    {"Electronvolt (eV)",        1.602176634e-19}
};

// ---------- Power (base: watt) ----------
const UnitDef POWER_UNITS[] = {
    {"Milliwatt (mW)",           1e-3},
    {"Watt (W)",                 1.0},
    {"Kilowatt (kW)",            1000.0},
    {"Megawatt (MW)",            1e6},
    {"Mechanical horsepower (hp)", 745.69987158227},
    {"Metric horsepower (PS)",   735.49875},
    {"BTU per hour (BTU/h)",     0.29307107017},
    {"Foot-pound/second",        1.3558179483314004}
};

// ---------- Time (base: second) ----------
const UnitDef TIME_UNITS[] = {
    {"Nanosecond (ns)",          1e-9},
    {"Microsecond (us)",         1e-6},
    {"Millisecond (ms)",         1e-3},
    {"Second (s)",               1.0},
    {"Minute (min)",             60.0},
    {"Hour (h)",                 3600.0},
    {"Day",                      86400.0},
    {"Week",                     604800.0},
    {"Year (365.25 days)",       31557600.0}
};

// ---------- Electrical (each quantity has its own base unit) ----------
const UnitDef VOLTAGE_UNITS[] = {
    {"Microvolt (uV)", 1e-6}, {"Millivolt (mV)", 1e-3}, {"Volt (V)", 1.0},
    {"Kilovolt (kV)", 1e3},   {"Megavolt (MV)", 1e6}
};
const UnitDef CURRENT_UNITS[] = {
    {"Microamp (uA)", 1e-6},  {"Milliamp (mA)", 1e-3},  {"Amp (A)", 1.0},
    {"Kiloamp (kA)", 1e3}
};
const UnitDef RESISTANCE_UNITS[] = {
    {"Milliohm (mohm)", 1e-3}, {"Ohm", 1.0},
    {"Kiloohm (kohm)", 1e3},   {"Megaohm (Mohm)", 1e6}
};
const UnitDef CAPACITANCE_UNITS[] = {
    {"Picofarad (pF)", 1e-12}, {"Nanofarad (nF)", 1e-9}, {"Microfarad (uF)", 1e-6},
    {"Millifarad (mF)", 1e-3}, {"Farad (F)", 1.0}
};
const UnitDef INDUCTANCE_UNITS[] = {
    {"Nanohenry (nH)", 1e-9},  {"Microhenry (uH)", 1e-6},
    {"Millihenry (mH)", 1e-3}, {"Henry (H)", 1.0}
};
const UnitDef CHARGE_UNITS[] = {   // base: coulomb
    {"Coulomb (C)", 1.0}, {"Milliamp-hour (mAh)", 3.6}, {"Amp-hour (Ah)", 3600.0}
};
const UnitDef FREQUENCY_UNITS[] = {
    {"Hertz (Hz)", 1.0}, {"Kilohertz (kHz)", 1e3},
    {"Megahertz (MHz)", 1e6}, {"Gigahertz (GHz)", 1e9}
};

#define UNIT_COUNT(arr) (static_cast<int>(sizeof(arr) / sizeof(arr[0])))

const UnitCat MAIN_CATEGORIES[] = {
    {"Length",      LENGTH_UNITS,   UNIT_COUNT(LENGTH_UNITS),   false},
    {"Mass",        MASS_UNITS,     UNIT_COUNT(MASS_UNITS),     false},
    {"Temperature", TEMP_UNITS,     UNIT_COUNT(TEMP_UNITS),     true},
    {"Volume",      VOLUME_UNITS,   UNIT_COUNT(VOLUME_UNITS),   false},
    {"Pressure",    PRESSURE_UNITS, UNIT_COUNT(PRESSURE_UNITS), false},
    {"Energy",      ENERGY_UNITS,   UNIT_COUNT(ENERGY_UNITS),   false},
    {"Power",       POWER_UNITS,    UNIT_COUNT(POWER_UNITS),    false},
    {"Time",        TIME_UNITS,     UNIT_COUNT(TIME_UNITS),     false}
};
const int MAIN_CATEGORY_COUNT = UNIT_COUNT(MAIN_CATEGORIES);
const int ELECTRICAL_MENU_NUMBER = MAIN_CATEGORY_COUNT + 1;

const UnitCat ELECTRICAL_CATEGORIES[] = {
    {"Voltage",     VOLTAGE_UNITS,     UNIT_COUNT(VOLTAGE_UNITS),     false},
    {"Current",     CURRENT_UNITS,     UNIT_COUNT(CURRENT_UNITS),     false},
    {"Resistance",  RESISTANCE_UNITS,  UNIT_COUNT(RESISTANCE_UNITS),  false},
    {"Capacitance", CAPACITANCE_UNITS, UNIT_COUNT(CAPACITANCE_UNITS), false},
    {"Inductance",  INDUCTANCE_UNITS,  UNIT_COUNT(INDUCTANCE_UNITS),  false},
    {"Charge",      CHARGE_UNITS,      UNIT_COUNT(CHARGE_UNITS),      false},
    {"Frequency",   FREQUENCY_UNITS,   UNIT_COUNT(FREQUENCY_UNITS),   false}
};
const int ELECTRICAL_CATEGORY_COUNT = UNIT_COUNT(ELECTRICAL_CATEGORIES);

// Index order for temperature: 0 = C, 1 = F, 2 = K, 3 = R
double tempToCelsius(int unit, double v) {
    switch (unit) {
        case 1:  return (v - 32.0) * 5.0 / 9.0;
        case 2:  return v - 273.15;
        case 3:  return (v - 491.67) * 5.0 / 9.0;
        default: return v;
    }
}

double tempFromCelsius(int unit, double c) {
    switch (unit) {
        case 1:  return c * 9.0 / 5.0 + 32.0;
        case 2:  return c + 273.15;
        case 3:  return (c + 273.15) * 9.0 / 5.0;
        default: return c;
    }
}

// General formatting with 10 significant digits. Unlike fx(), this keeps tiny
// and huge results readable (e.g. 1 eV in joules, or 1 year in nanoseconds).
string fmtUnit(double v) {
    ostringstream out;
    out << setprecision(10) << v;
    return out.str();
}

void printUnitList(const UnitCat& cat) {
    for (int i = 0; i < cat.count; ++i) {
        cout << "[" << (i + 1) << "] " << cat.units[i].name << "\n";
    }
}

void convertInCategory(const UnitCat& cat) {
    cout << "\n--- " << cat.title << " Conversion ---\n";
    printUnitList(cat);

    int from = readChoice("Convert FROM (number): ");
    if (from < 1 || from > cat.count) {
        cout << "Invalid unit choice.\n";
        return;
    }
    int to = readChoice("Convert TO (number): ");
    if (to < 1 || to > cat.count) {
        cout << "Invalid unit choice.\n";
        return;
    }

    vector<double> in;
    if (!readNumbers("Enter value: ", 1, in)) {
        return;
    }
    double val = in[0];
    --from;
    --to;

    double result = 0.0;
    if (cat.isTemperature) {
        double c = tempToCelsius(from, val);
        // Reject values below absolute zero
        if (c < -273.15 - 1e-9) {
            cout << "Invalid input: temperature is below absolute zero.\n";
            return;
        }
        result = tempFromCelsius(to, c);
        if (fabs(result) < 1e-9) result = 0.0; // hides floating-point noise
    } else {
        result = val * cat.units[from].factor / cat.units[to].factor;
    }

    cout << fmtUnit(val) << " " << cat.units[from].name << " = "
         << fmtUnit(result) << " " << cat.units[to].name << "\n";
}

void electricalConversionMenu() {
    while (true) {
        cout << "\n--- Electrical Unit Conversions ---\n";
        for (int i = 0; i < ELECTRICAL_CATEGORY_COUNT; ++i) {
            cout << "[" << (i + 1) << "] " << ELECTRICAL_CATEGORIES[i].title << "\n";
        }
        cout << "[0] Back\n";
        int choice = readChoice("Select: ");
        if (choice == 0) {
            return;
        }
        if (choice < 1 || choice > ELECTRICAL_CATEGORY_COUNT) {
            cout << "Invalid choice.\n";
            continue;
        }
        convertInCategory(ELECTRICAL_CATEGORIES[choice - 1]);
    }
}

void unitConversionMenu() {
    while (true) {
        cout << "\n--- Unit Conversions ---\n";
        for (int i = 0; i < MAIN_CATEGORY_COUNT; ++i) {
            cout << "[" << (i + 1) << "] " << MAIN_CATEGORIES[i].title << "\n";
        }
        cout << "[" << ELECTRICAL_MENU_NUMBER << "] Electrical (Voltage, Current, Resistance, "
             << "Capacitance, Inductance, Charge, Frequency)\n";
        cout << "[0] Back\n";

        int type = readChoice("Select: ");
        if (type == 0) {
            return;
        }
        if (type >= 1 && type <= MAIN_CATEGORY_COUNT) {
            convertInCategory(MAIN_CATEGORIES[type - 1]);
        } else if (type == ELECTRICAL_MENU_NUMBER) {
            electricalConversionMenu();
        } else {
            cout << "Invalid conversion choice.\n";
        }
    }
}

// ============================================================================
// END OF UNIT CONVERSIONS
// ============================================================================

void solverTrig() {
    cout << "\n--- Trigonometry (Input in Degrees) ---\n";
    vector<double> in;
    if (!readNumbers("Angle (deg): ", 1, in)) {
        return;
    }
    double deg = in[0];
    double rad = degToRad(deg);
    double s = sin(rad);
    double c = cos(rad);
    if (fabs(s) < 1e-12) s = 0.0; // hides floating-point noise like sin(180) = 1.2e-16
    if (fabs(c) < 1e-12) c = 0.0;

    cout << "Angle in radians = " << fx(rad) << "\n";
    cout << "sin(" << fx(deg) << ") = " << fx(s) << "\n";
    cout << "cos(" << fx(deg) << ") = " << fx(c) << "\n";
    if (c == 0.0) {
        cout << "tan(" << fx(deg) << ") = Undefined (cos = 0)\n";
    } else {
        cout << "tan(" << fx(deg) << ") = " << fx(s / c) << "\n";
    }
}

void solverStats() {
    cout << "\n--- Statistics ---\n";
    int n = readChoice("How many numbers? ");
    if (n <= 0) {
        cout << "Enter a positive whole-number count.\n";
        return;
    }

    vector<double> nums;
    while (static_cast<int>(nums.size()) < n) {
        cout << "Enter " << (n - static_cast<int>(nums.size())) << " more value(s) separated by spaces";
        string line;
        if (!promptLine(": ", line)) {
            return;
        }
        istringstream in(line);
        double x = 0.0;
        while (static_cast<int>(nums.size()) < n && (in >> x)) {
            nums.push_back(x);
        }
        if (in.fail() && !in.eof()) {
            cout << "Invalid number entered.\n";
            return;
        }
    }

    double sum = 0.0;
    for (size_t i = 0; i < nums.size(); ++i) {
        sum += nums[i];
    }
    double mean = sum / n;
    double sqDiffSum = 0.0;
    for (size_t i = 0; i < nums.size(); ++i) {
        sqDiffSum += pow(nums[i] - mean, 2);
    }
    double sampleSd = (n > 1) ? sqrt(sqDiffSum / (n - 1)) : 0.0;
    double popSd = sqrt(sqDiffSum / n);

    vector<double> sorted = nums;
    sort(sorted.begin(), sorted.end());
    double median = (n % 2 == 1)
                        ? sorted[n / 2]
                        : (sorted[n / 2 - 1] + sorted[n / 2]) / 2.0;

    cout << "\n";
    cout << left << setw(22) << "Count:" << right << setw(14) << n << "\n";
    cout << left << setw(22) << "Sum:" << right << setw(14) << fx(sum) << "\n";
    cout << left << setw(22) << "Mean:" << right << setw(14) << fx(mean) << "\n";
    cout << left << setw(22) << "Median:" << right << setw(14) << fx(median) << "\n";
    cout << left << setw(22) << "Min:" << right << setw(14) << fx(sorted.front()) << "\n";
    cout << left << setw(22) << "Max:" << right << setw(14) << fx(sorted.back()) << "\n";
    cout << left << setw(22) << "Range:" << right << setw(14) << fx(sorted.back() - sorted.front()) << "\n";
    cout << left << setw(22) << "Std Dev (sample):" << right << setw(14) << fx(sampleSd) << "\n";
    cout << left << setw(22) << "Std Dev (population):" << right << setw(14) << fx(popSd) << "\n";
}

void printMatrix2(const string& label, const double m[2][2]) {
    cout << label << "\n";
    for (int r = 0; r < 2; ++r) {
        cout << "[ " << setw(10) << fx(m[r][0]) << " " << setw(10) << fx(m[r][1]) << " ]\n";
    }
}

bool readMatrix2(const string& name, double m[2][2]) {
    vector<double> v;
    if (!readNumbers("Enter Matrix " + name + " (4 values row-by-row): ", 4, v)) {
        return false;
    }
    m[0][0] = v[0]; m[0][1] = v[1];
    m[1][0] = v[2]; m[1][1] = v[3];
    return true;
}

void solverMatrix() {
    cout << "\n--- 2x2 Matrix Operations ---\n";
    cout << "[1] A + B\n[2] A - B\n[3] A x B\n[4] Determinant of A\n[5] Inverse of A\n[6] Transpose of A\n";
    int op = readChoice("Select: ");
    if (op < 1 || op > 6) {
        cout << "Invalid matrix operation.\n";
        return;
    }

    double a[2][2], b[2][2], res[2][2];
    if (!readMatrix2("A", a)) {
        return;
    }
    if (op <= 3 && !readMatrix2("B", b)) {
        return;
    }

    cout << "\n";
    if (op == 1 || op == 2) {
        double sign = (op == 1) ? 1.0 : -1.0;
        for (int r = 0; r < 2; ++r)
            for (int c = 0; c < 2; ++c)
                res[r][c] = a[r][c] + sign * b[r][c];
        printMatrix2(op == 1 ? "A + B =" : "A - B =", res);
    } else if (op == 3) {
        for (int r = 0; r < 2; ++r)
            for (int c = 0; c < 2; ++c)
                res[r][c] = a[r][0] * b[0][c] + a[r][1] * b[1][c];
        printMatrix2("A x B =", res);
    } else {
        double det = (a[0][0] * a[1][1]) - (a[0][1] * a[1][0]);
        if (op == 4) {
            cout << "Determinant of A = " << fx(det) << "\n";
        } else if (op == 5) {
            if (fabs(det) < 1e-12) {
                cout << "Matrix A is singular (determinant = 0), so it has no inverse.\n";
            } else {
                res[0][0] =  a[1][1] / det; res[0][1] = -a[0][1] / det;
                res[1][0] = -a[1][0] / det; res[1][1] =  a[0][0] / det;
                printMatrix2("Inverse of A =", res);
            }
        } else {
            res[0][0] = a[0][0]; res[0][1] = a[1][0];
            res[1][0] = a[0][1]; res[1][1] = a[1][1];
            printMatrix2("Transpose of A =", res);
        }
    }
}

void solverQuadratic() {
    cout << "\n--- Quadratic Solver (ax^2 + bx + c = 0) ---\n";
    vector<double> v;
    if (!readNumbers("Enter a, b, c: ", 3, v)) {
        return;
    }
    double a = v[0], b = v[1], c = v[2];

    if (fabs(a) < 1e-12) {
        if (fabs(b) < 1e-12) {
            cout << (fabs(c) < 1e-12 ? "Every x is a solution (0 = 0).\n" : "No solution.\n");
        } else {
            cout << "Not quadratic (a = 0). Linear root: x = " << fx(-c / b) << "\n";
        }
        return;
    }

    double disc = b * b - 4.0 * a * c;
    cout << "Discriminant = " << fx(disc) << "\n";
    if (fabs(disc) < 1e-12) {
        cout << "One repeated real root: x = " << fx(-b / (2.0 * a)) << "\n";
    } else if (disc > 0.0) {
        double r1 = (-b + sqrt(disc)) / (2.0 * a);
        double r2 = (-b - sqrt(disc)) / (2.0 * a);
        cout << "Real roots: x1 = " << fx(r1) << ", x2 = " << fx(r2) << "\n";
    } else {
        double realPart = -b / (2.0 * a);
        double imagPart = sqrt(-disc) / (2.0 * fabs(a));
        cout << "Complex roots: x1 = " << fx(realPart) << " + " << fx(imagPart) << "i, "
             << "x2 = " << fx(realPart) << " - " << fx(imagPart) << "i\n";
    }
}

void solverComplex() {
    cout << "\n--- Complex Numbers (a+bi, c+di) ---\n";
    vector<double> v1, v2;
    if (!readNumbers("Enter z1 real and imag: ", 2, v1)) {
        return;
    }
    if (!readNumbers("Enter z2 real and imag: ", 2, v2)) {
        return;
    }
    complex<double> z1(v1[0], v1[1]), z2(v2[0], v2[1]);

    cout << "\nz1 = " << complexStr(z1) << "\n";
    cout << "z2 = " << complexStr(z2) << "\n";
    cout << "Sum:        " << complexStr(z1 + z2) << "\n";
    cout << "Difference: " << complexStr(z1 - z2) << "\n";
    cout << "Product:    " << complexStr(z1 * z2) << "\n";
    if (abs(z2) < 1e-12) {
        cout << "Quotient:   Undefined (z2 = 0)\n";
    } else {
        cout << "Quotient:   " << complexStr(z1 / z2) << "\n";
    }
    cout << "|z1| = " << fx(abs(z1)) << ", angle(z1) = " << fx(arg(z1) * 180.0 / PI) << " deg\n";
    cout << "|z2| = " << fx(abs(z2)) << ", angle(z2) = " << fx(arg(z2) * 180.0 / PI) << " deg\n";
}

void solverOhm() {
    cout << "\n--- Ohm's Law (V = I * R) ---\n";
    cout << "[1] Find Voltage V (given I, R)\n";
    cout << "[2] Find Current I (given V, R)\n";
    cout << "[3] Find Resistance R (given V, I)\n";
    int mode = readChoice("Select: ");
    if (mode < 1 || mode > 3) {
        cout << "Invalid Ohm's Law choice.\n";
        return;
    }

    vector<double> v;
    double volts = 0.0, amps = 0.0, ohms = 0.0;
    if (mode == 1) {
        if (!readNumbers("Enter Current I (Amps) and Resistance R (Ohms): ", 2, v)) return;
        amps = v[0]; ohms = v[1];
        volts = amps * ohms;
    } else if (mode == 2) {
        if (!readNumbers("Enter Voltage V (Volts) and Resistance R (Ohms): ", 2, v)) return;
        volts = v[0]; ohms = v[1];
        if (fabs(ohms) < 1e-12) {
            cout << "Resistance cannot be zero when solving for current.\n";
            return;
        }
        amps = volts / ohms;
    } else {
        if (!readNumbers("Enter Voltage V (Volts) and Current I (Amps): ", 2, v)) return;
        volts = v[0]; amps = v[1];
        if (fabs(amps) < 1e-12) {
            cout << "Current cannot be zero when solving for resistance.\n";
            return;
        }
        ohms = volts / amps;
    }
    cout << "Voltage    V = " << fx(volts) << " Volts\n";
    cout << "Current    I = " << fx(amps) << " Amps\n";
    cout << "Resistance R = " << fx(ohms) << " Ohms\n";
    cout << "Power      P = " << fx(volts * amps) << " Watts\n";
}

void advancedMathSolverMenu() {
    int choice = -1;
    while (choice != 0) {
        cout << "\n--- ADVANCED MATH SOLVER ---\n";
        cout << "[1] Trigonometry\n";
        cout << "[2] Statistics\n";
        cout << "[3] Matrices (2x2)\n";
        cout << "[4] Quadratic Equation\n";
        cout << "[5] Complex Numbers\n";
        cout << "[6] Ohm's Law\n";
        cout << "[0] Back\n";
        choice = readChoice("Choice: ");
        switch (choice) {
            case 1: solverTrig(); break;
            case 2: solverStats(); break;
            case 3: solverMatrix(); break;
            case 4: solverQuadratic(); break;
            case 5: solverComplex(); break;
            case 6: solverOhm(); break;
            case 0: break;
            default: cout << "Invalid choice.\n"; break;
        }
    }
}

enum AngleMode { DEGREES, RADIANS, GRADIANS };

struct SciState {
    AngleMode mode;
    double ans;
    double memory;
    bool sciFormat;
};
SciState g_sci = { DEGREES, 0.0, 0.0, false };

const char* modeName(AngleMode m) {
    return (m == DEGREES) ? "DEG" : (m == RADIANS) ? "RAD" : "GRAD";
}

bool isBad(double v) {
    return v != v || fabs(v) > 1.7e308;
}

bool isWhole(double x) {
    return fabs(x - floor(x + 0.5)) < 1e-9;
}

double toRad(double x) {
    if (g_sci.mode == DEGREES) return x * PI / 180.0;
    if (g_sci.mode == GRADIANS) return x * PI / 200.0;
    return x;
}

double fromRad(double r) {
    if (g_sci.mode == DEGREES) return r * 180.0 / PI;
    if (g_sci.mode == GRADIANS) return r * 200.0 / PI;
    return r;
}

// Removes tiny floating-point noise such as sin(180) = 1.2e-16
double tidy(double r) {
    return (fabs(r) < 1e-12) ? 0.0 : r;
}

double factorial(double x) {
    if (x < 0 || !isWhole(x)) throw runtime_error("Factorial needs a whole number >= 0");
    if (x > 170) throw runtime_error("Factorial too large (max 170)");
    double r = 1.0;
    for (int i = 2; i <= static_cast<int>(floor(x + 0.5)); ++i) r *= i;
    return r;
}

double safePow(double base, double ex) {
    if (base == 0.0 && ex < 0.0) throw runtime_error("Division by zero");
    if (base < 0.0 && !isWhole(ex)) throw runtime_error("Math error (negative base with fractional power)");
    double r = pow(base, isWhole(ex) ? floor(ex + 0.5) : ex);
    if (isBad(r)) throw runtime_error("Math error (result too large)");
    return r;
}

void needArgs(const string& name, const vector<double>& a, size_t n) {
    if (a.size() != n) {
        throw runtime_error(name + " needs " + (n == 1 ? "1 argument" : "2 arguments"));
    }
}

double callFunction(const string& name, const vector<double>& a) {
    if (name == "sin") { needArgs(name, a, 1); return tidy(sin(toRad(a[0]))); }
    if (name == "cos") { needArgs(name, a, 1); return tidy(cos(toRad(a[0]))); }
    if (name == "tan") {
        needArgs(name, a, 1);
        double rad = toRad(a[0]);
        if (fabs(cos(rad)) < 1e-12) throw runtime_error("tan is undefined here");
        return tidy(tan(rad));
    }
    if (name == "sec" || name == "csc" || name == "cot") {
        needArgs(name, a, 1);
        double rad = toRad(a[0]);
        double s = sin(rad), c = cos(rad);
        double den = (name == "sec") ? c : s;
        if (name == "cot") {
            if (fabs(s) < 1e-12) throw runtime_error("cot is undefined here");
            return tidy(c / s);
        }
        if (fabs(den) < 1e-12) throw runtime_error(name + " is undefined here");
        return tidy(1.0 / den);
    }
    if (name == "asin" || name == "acos") {
        needArgs(name, a, 1);
        if (a[0] < -1.0 - 1e-12 || a[0] > 1.0 + 1e-12) throw runtime_error(name + " needs a value between -1 and 1");
        double x = max(-1.0, min(1.0, a[0]));
        return tidy(fromRad(name == "asin" ? asin(x) : acos(x)));
    }
    if (name == "atan") { needArgs(name, a, 1); return tidy(fromRad(atan(a[0]))); }
    if (name == "atan2") { needArgs(name, a, 2); return tidy(fromRad(atan2(a[0], a[1]))); }

    if (name == "sinh") { needArgs(name, a, 1); return sinh(a[0]); }
    if (name == "cosh") { needArgs(name, a, 1); return cosh(a[0]); }
    if (name == "tanh") { needArgs(name, a, 1); return tanh(a[0]); }
    if (name == "asinh") { needArgs(name, a, 1); return log(a[0] + sqrt(a[0] * a[0] + 1.0)); }
    if (name == "acosh") {
        needArgs(name, a, 1);
        if (a[0] < 1.0) throw runtime_error("acosh needs a value >= 1");
        return log(a[0] + sqrt(a[0] * a[0] - 1.0));
    }
    if (name == "atanh") {
        needArgs(name, a, 1);
        if (a[0] <= -1.0 || a[0] >= 1.0) throw runtime_error("atanh needs a value between -1 and 1");
        return 0.5 * log((1.0 + a[0]) / (1.0 - a[0]));
    }

    if (name == "log" || name == "log10" || name == "ln" || name == "log2") {
        needArgs(name, a, 1);
        if (a[0] <= 0.0) throw runtime_error("Logarithm needs a value > 0");
        if (name == "ln") return log(a[0]);
        if (name == "log2") return log(a[0]) / log(2.0);
        double r = log10(a[0]);
        return isWhole(r) ? floor(r + 0.5) : r; // exact for powers of 10
    }
    if (name == "logb") {
        needArgs(name, a, 2);
        if (a[0] <= 0.0 || fabs(a[0] - 1.0) < 1e-12 || a[1] <= 0.0) throw runtime_error("logb(base, x) needs base > 0, base != 1, x > 0");
        return log(a[1]) / log(a[0]);
    }
    if (name == "exp") { needArgs(name, a, 1); return safePow(E_CONST, a[0]); }
    if (name == "sqrt") {
        needArgs(name, a, 1);
        if (a[0] < 0.0) throw runtime_error("Square root of a negative number");
        return sqrt(a[0]);
    }
    if (name == "cbrt") { needArgs(name, a, 1); return cbrt(a[0]); }
    if (name == "sq") { needArgs(name, a, 1); return a[0] * a[0]; }
    if (name == "inv") {
        needArgs(name, a, 1);
        if (a[0] == 0.0) throw runtime_error("Division by zero");
        return 1.0 / a[0];
    }
    if (name == "pow") { needArgs(name, a, 2); return safePow(a[0], a[1]); }
    if (name == "root") {
        needArgs(name, a, 2);
        if (a[0] == 0.0) throw runtime_error("Root index cannot be 0");
        if (a[1] < 0.0) {
            if (!isWhole(a[0]) || fmod(floor(a[0] + 0.5), 2.0) == 0.0) throw runtime_error("Even root of a negative number");
            return -pow(-a[1], 1.0 / a[0]);
        }
        return pow(a[1], 1.0 / a[0]);
    }
    if (name == "hypot") { needArgs(name, a, 2); return sqrt(a[0] * a[0] + a[1] * a[1]); }
    if (name == "mod") {
        needArgs(name, a, 2);
        if (a[1] == 0.0) throw runtime_error("Division by zero");
        return fmod(a[0], a[1]);
    }

    if (name == "abs") { needArgs(name, a, 1); return fabs(a[0]); }
    if (name == "floor") { needArgs(name, a, 1); return floor(a[0]); }
    if (name == "ceil") { needArgs(name, a, 1); return ceil(a[0]); }
    if (name == "trunc") { needArgs(name, a, 1); return (a[0] < 0) ? ceil(a[0]) : floor(a[0]); }
    if (name == "sign") { needArgs(name, a, 1); return (a[0] > 0) - (a[0] < 0); }
    if (name == "round") {
        if (a.size() == 1) return floor(fabs(a[0]) + 0.5) * (a[0] < 0 ? -1.0 : 1.0);
        needArgs(name, a, 2);
        double scale = pow(10.0, floor(a[1] + 0.5));
        return floor(fabs(a[0]) * scale + 0.5) / scale * (a[0] < 0 ? -1.0 : 1.0);
    }
    if (name == "torad") { needArgs(name, a, 1); return a[0] * PI / 180.0; }
    if (name == "todeg") { needArgs(name, a, 1); return a[0] * 180.0 / PI; }
    if (name == "min" || name == "max") {
        if (a.empty()) throw runtime_error(name + " needs at least 1 argument");
        double r = a[0];
        for (size_t i = 1; i < a.size(); ++i) r = (name == "min") ? min(r, a[i]) : max(r, a[i]);
        return r;
    }

    if (name == "fact") { needArgs(name, a, 1); return factorial(a[0]); }
    if (name == "ncr" || name == "npr") {
        needArgs(name, a, 2);
        if (!isWhole(a[0]) || !isWhole(a[1]) || a[0] < 0 || a[1] < 0 || a[1] > a[0]) {
            throw runtime_error(name + "(n, r) needs whole numbers with 0 <= r <= n");
        }
        double n = floor(a[0] + 0.5), r = floor(a[1] + 0.5), result = 1.0;
        if (name == "npr") {
            for (double i = 0; i < r; ++i) result *= (n - i);
        } else {
            for (double i = 1; i <= r; ++i) result = result * (n - r + i) / i;
        }
        return floor(result + 0.5);
    }

    throw runtime_error("Unknown function '" + name + "'");
}

// Recursive-descent parser: handles + - * / % ^ ! parentheses, constants,
// functions, implicit multiplication (2pi, 3(4+1)) and unary signs.
class ExprParser {
public:
    ExprParser(const string& text) : s(text), pos(0) {}

    double parse() {
        double v = expr();
        skipSpaces();
        if (pos < s.size()) {
            throw runtime_error(string("Unexpected '") + s[pos] + "'");
        }
        return v;
    }

private:
    string s;
    size_t pos;

    void skipSpaces() {
        while (pos < s.size() && isspace(static_cast<unsigned char>(s[pos]))) ++pos;
    }

    bool match(char c) {
        skipSpaces();
        if (pos < s.size() && s[pos] == c) {
            ++pos;
            return true;
        }
        return false;
    }

    // expr := term (('+' | '-') term)*
    double expr() {
        double v = term();
        while (true) {
            if (match('+')) v += term();
            else if (match('-')) v -= term();
            else break;
        }
        return v;
    }

    // term := unary (('*' | '/' | '%' | implicit) unary)*
    double term() {
        double v = unary();
        while (true) {
            skipSpaces();
            if (match('*')) {
                v *= unary();
            } else if (match('/')) {
                double d = unary();
                if (d == 0.0) throw runtime_error("Division by zero");
                v /= d;
            } else if (match('%')) {
                double d = unary();
                if (d == 0.0) throw runtime_error("Division by zero");
                v = fmod(v, d);
            } else if (pos < s.size() && (s[pos] == '(' || isalpha(static_cast<unsigned char>(s[pos])))) {
                v *= unary();
            } else {
                break;
            }
        }
        return v;
    }

    // unary := ('-' | '+') unary | power
    double unary() {
        if (match('-')) return -unary();
        if (match('+')) return unary();
        return power();
    }

    // power := postfix ('^' unary)?   (right-associative)
    double power() {
        double base = postfix();
        if (match('^')) {
            double ex = unary();
            return safePow(base, ex);
        }
        return base;
    }

    // postfix := primary '!'*
    double postfix() {
        double v = primary();
        while (match('!')) v = factorial(v);
        return v;
    }

    string readName() {
        size_t start = pos;
        while (pos < s.size() && isalpha(static_cast<unsigned char>(s[pos]))) ++pos;
        string name = s.substr(start, pos - start);
        size_t afterLetters = pos;
        while (pos < s.size() && isdigit(static_cast<unsigned char>(s[pos]))) ++pos;
        string withDigits = name + s.substr(afterLetters, pos - afterLetters);
        if (withDigits == "log10" || withDigits == "log2" || withDigits == "atan2") return withDigits;
        pos = afterLetters;
        return name;
    }

    double primary() {
        skipSpaces();
        if (pos >= s.size()) throw runtime_error("Unexpected end of expression");
        char c = s[pos];

        if (isdigit(static_cast<unsigned char>(c)) || c == '.') {
            const char* start = s.c_str() + pos;
            char* end = 0;
            double v = strtod(start, &end);
            if (end == start) throw runtime_error("Bad number");
            pos += static_cast<size_t>(end - start);
            return v;
        }

        if (c == '(') {
            ++pos;
            double v = expr();
            if (!match(')')) throw runtime_error("Missing ')'");
            return v;
        }

        if (isalpha(static_cast<unsigned char>(c))) {
            string name = readName();
            if (name == "pi") return PI;
            if (name == "e") return E_CONST;
            if (name == "ans") return g_sci.ans;
            if (name == "mem") return g_sci.memory;
            if (name == "rand") return static_cast<double>(rand()) / (static_cast<double>(RAND_MAX) + 1.0);

            vector<double> args;
            skipSpaces();
            if (pos < s.size() && s[pos] == '(') {
                ++pos;
                skipSpaces();
                if (!(pos < s.size() && s[pos] == ')')) {
                    args.push_back(expr());
                    while (match(',')) args.push_back(expr());
                }
                if (!match(')')) throw runtime_error("Missing ')'");
            } else {
                args.push_back(unary());
            }
            double r = callFunction(name, args);
            if (isBad(r)) throw runtime_error("Math error");
            return r;
        }

        throw runtime_error(string("Unexpected '") + c + "'");
    }
};

string formatResult(double v) {
    if (v == 0.0) v = 0.0; // turns -0 into 0
    ostringstream out;
    if (g_sci.sciFormat) {
        out << scientific << setprecision(9) << v;
    } else {
        out << setprecision(12) << v;
    }
    return out.str();
}

string toBase(long long n, int base) {
    if (n == 0) return "0";
    const char* digits = "0123456789ABCDEF";
    bool neg = n < 0;
    unsigned long long u = neg ? static_cast<unsigned long long>(-n) : static_cast<unsigned long long>(n);
    string out;
    while (u > 0) {
        out.insert(out.begin(), digits[u % base]);
        u /= base;
    }
    return neg ? "-" + out : out;
}

void printSciHelp() {
    cout << "\nType any expression and press Enter. Examples:\n";
    cout << "  2+3*4        (2+3)^2        sqrt(144)      5!        2pi        sin(30)+cos(60)\n";
    cout << "  ncr(10,3)    npr(10,3)      log(1000)      ln(e)     root(3,27) 10 % 3\n";
    cout << "Functions: sin cos tan sec csc cot asin acos atan atan2 sinh cosh tanh asinh acosh atanh\n";
    cout << "           log (base 10) ln log2 logb(b,x) exp sqrt cbrt root(n,x) pow sq inv hypot mod\n";
    cout << "           abs floor ceil trunc round round(x,n) sign min max fact ncr npr torad todeg\n";
    cout << "Constants: pi  e  ans (last result)  mem (memory)  rand (random 0-1)\n";
    cout << "Commands : deg | rad | grad  (angle mode)    sci  (toggle scientific notation)\n";
    cout << "           ms (store ans in memory)  mr (show memory)  mc (clear memory)  m+  m-\n";
    cout << "           base <number>  (show in bin/oct/dec/hex)    frombase <b> <digits>\n";
    cout << "           help    back (return to the menu)\n";
}

void evaluateLine(const string& text) {
    try {
        ExprParser parser(text);
        double r = parser.parse();
        if (isBad(r)) throw runtime_error("Math error");
        g_sci.ans = r;
        cout << "= " << formatResult(r) << "\n";
    } catch (const exception& ex) {
        cout << "Error: " << ex.what() << "\n";
    }
}

void scientificCalculatorMenu() {
    cout << "\n--- SCIENTIFIC CALCULATOR ---\n";
    cout << "Angle mode: " << modeName(g_sci.mode) << "   |   type 'help' for all functions, 'back' to leave\n";

    string line;
    while (true) {
        if (!promptLine(string("[") + modeName(g_sci.mode) + "] > ", line)) {
            return;
        }

        size_t first = line.find_first_not_of(" \t\r");
        size_t last = line.find_last_not_of(" \t\r");
        string text = line.substr(first, last - first + 1);
        for (size_t i = 0; i < text.size(); ++i) {
            text[i] = static_cast<char>(tolower(static_cast<unsigned char>(text[i])));
        }

        if (text == "back" || text == "exit" || text == "quit" || text == "q") {
            return;
        } else if (text == "help") {
            printSciHelp();
        } else if (text == "deg") {
            g_sci.mode = DEGREES;
            cout << "Angle mode: DEG\n";
        } else if (text == "rad") {
            g_sci.mode = RADIANS;
            cout << "Angle mode: RAD\n";
        } else if (text == "grad") {
            g_sci.mode = GRADIANS;
            cout << "Angle mode: GRAD\n";
        } else if (text == "mode") {
            cout << "Angle mode: " << modeName(g_sci.mode) << "\n";
        } else if (text == "sci") {
            g_sci.sciFormat = !g_sci.sciFormat;
            cout << "Scientific notation: " << (g_sci.sciFormat ? "ON" : "OFF") << "\n";
        } else if (text == "ms") {
            g_sci.memory = g_sci.ans;
            cout << "Memory = " << formatResult(g_sci.memory) << "\n";
        } else if (text == "m+") {
            g_sci.memory += g_sci.ans;
            cout << "Memory = " << formatResult(g_sci.memory) << "\n";
        } else if (text == "m-") {
            g_sci.memory -= g_sci.ans;
            cout << "Memory = " << formatResult(g_sci.memory) << "\n";
        } else if (text == "mr") {
            cout << "Memory = " << formatResult(g_sci.memory) << "\n";
        } else if (text == "mc") {
            g_sci.memory = 0.0;
            cout << "Memory cleared.\n";
        } else if (text.compare(0, 5, "base ") == 0) {
            try {
                ExprParser parser(text.substr(5));
                double v = parser.parse();
                if (!isWhole(v) || fabs(v) > 9e15) throw runtime_error("base needs a whole number");
                long long n = static_cast<long long>(floor(v + 0.5));
                cout << "BIN: " << toBase(n, 2) << "\nOCT: " << toBase(n, 8)
                     << "\nDEC: " << toBase(n, 10) << "\nHEX: " << toBase(n, 16) << "\n";
                g_sci.ans = static_cast<double>(n);
            } catch (const exception& ex) {
                cout << "Error: " << ex.what() << "\n";
            }
        } else if (text.compare(0, 9, "frombase ") == 0) {
            istringstream in(text.substr(9));
            int base = 0;
            string digits, extra;
            if (!(in >> base >> digits) || (in >> extra) || base < 2 || base > 16) {
                cout << "Usage: frombase <base 2-16> <digits>   e.g. frombase 16 ff\n";
                continue;
            }
            bool neg = false;
            size_t i = 0;
            if (digits[0] == '-') { neg = true; i = 1; }
            double value = 0.0;
            bool ok = i < digits.size();
            for (; i < digits.size() && ok; ++i) {
                char d = digits[i];
                int dv = isdigit(static_cast<unsigned char>(d)) ? d - '0'
                       : (d >= 'a' && d <= 'f') ? d - 'a' + 10 : 99;
                if (dv >= base) ok = false;
                else value = value * base + dv;
            }
            if (!ok) {
                cout << "Invalid digit for base " << base << ".\n";
            } else {
                if (neg) value = -value;
                g_sci.ans = value;
                cout << "= " << formatResult(value) << "\n";
            }
        } else {
            evaluateLine(text);
        }
    }
}

} // namespace

void runEngineeringCalculator() {
    FormatGuard guard;
    static bool seeded = false;
    if (!seeded) {
        srand(static_cast<unsigned int>(time(0)));
        seeded = true;
    }

    int choice = -1;
    while (choice != 0) {
        cout << "\n--- ADVANCED ENGINEERING CALCULATOR ---\n";
        cout << "[1] Scientific Calculator\n";
        cout << "[2] Unit Converter\n";
        cout << "[3] Advanced Math Solver (Trig, Statistics, Matrices, Equations, Complex, Ohm's Law)\n";
        cout << "[0] Back to Dashboard\n";
        choice = readChoice("Choice: ");

        switch (choice) {
            case 1: scientificCalculatorMenu(); break;
            case 2: unitConversionMenu(); break;
            case 3: advancedMathSolverMenu(); break;
            case 0: break;
            default: cout << "Invalid choice.\n"; break;
        }
    }
}