#include "messaging_and_online_tutor.hpp"
#include "admin_panel.hpp" // Declares workspace, messaging, and tutor functions
#include <algorithm> // Provides transform for case-insensitive text
#include <cctype>  // Provides tolower and isspace
#include <cstdlib> // Provides strtod
#include <ctime>   // Provides time and strftime for message timestamps
#include <filesystem> // Provides filesystem directory helpers
#include <fstream> // Provides ifstream and ofstream
#include <iomanip> // Provides setw, left, fixed, setprecision
#include <iostream>// Provides cin and cout
#include <limits>  // Provides numeric_limits
#include <sstream> // Provides stringstream
#include <string>  // Provides string
#include <type_traits> // Provides enable_if/is_enum used to read the user's role from Session
#include <vector>  // Provides vector

using namespace std; // Brings std names into comms.cpp
namespace fs = filesystem;

namespace { // Private helpers for workspace, messaging, and online tutors

// (Team collaboration & messaging helpers now live in the second namespace below)

// ============================================================================
//  ONLINE TUTOR (ROLE-AWARE)
//  Student  -> browse, skill check, book & pay (1 h), bookings, reviews
//  Engineer -> expert mentors, professional skill check, consultations (1-4 h)
//  Tutor    -> own profile, verification & badge, schedule, incoming bookings,
//              earnings payout, reviews
//  Admin    -> verify tutor credentials, tutor directory, payments overview
//  Data files (all in data/):
//    tutors.txt          id|name|specialty|verification|schedule|rate|ratingSum|ratingCount|owner
//    tutor_bookings.txt  student|tutorId|tutorName|slot|PAID:amount|STATUS|hours
//    tutor_reviews.txt   tutorId|student|rating|bookingNo|comment
// ============================================================================

#define PLATFORM_FEE (getCommissionRate())
constexpr int    PASS_SCORE   = 80;   // skill assessment pass mark (percent)

struct TutorProfile {
    string id;
    string name;
    string specialty;
    string verificationStatus;
    string scheduleSlot;       // one or more slots separated by ';'
    double hourlyRate = 0.0;
    double ratingSum = 0.0;
    int ratingCount = 0;
    string owner;              // username of the tutor account that owns this profile ("" = sample profile)
};

// Booking status: BOOKED (paid, held) -> COMPLETED (released) -> PAIDOUT (tutor withdrew)
//                 BOOKED -> CANCELLED (student cancelled, refunded)
//                 BOOKED -> DECLINED (tutor declined, refund waiting) -> REFUNDED
struct Booking {
    int no = 0;                // booking number = its position in the file
    string student, tutorId, tutorName, slot;
    double amount = 0.0;
    string status = "BOOKED";
    int hours = 1;
};

struct ReviewEntry {
    string tutorId, student, comment;
    double rating = 5.0;
    int bookingNo = 0;
};

struct TutorStore {
    vector<TutorProfile> tutors;
    vector<Booking> bookings;
    vector<ReviewEntry> reviews;
};

// ---------------------------------------------------------------- text helpers
string trimText(const string& s) {
    size_t a = 0;
    while (a < s.size() && isspace(static_cast<unsigned char>(s[a]))) ++a;
    size_t b = s.size();
    while (b > a && isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

string lowerText(string s) {
    transform(s.begin(), s.end(), s.begin(),
              [](unsigned char c) { return static_cast<char>(tolower(c)); });
    return s;
}

// Makes user text safe for the '|' separated data files
string cleanField(string s) {
    for (char& c : s) {
        if (c == '|') c = '/';
        else if (c == '\n' || c == '\r') c = ' ';
    }
    return trimText(s);
}

vector<string> splitBar(const string& line, char sep = '|') {
    vector<string> f;
    string cur;
    for (char c : line) {
        if (c == sep) { f.push_back(cur); cur.clear(); }
        else if (c != '\r') cur.push_back(c);
    }
    f.push_back(cur);
    return f;
}

string money(double v) {
    ostringstream o;
    o << "PHP " << fixed << setprecision(2) << v;
    return o.str();
}

string fitText(const string& s, size_t w) {
    return s.size() <= w ? s : s.substr(0, w - 2) + "..";
}

// ---------------------------------------------------------------- input helpers
string readLn(const string& prompt) {
    cout << prompt;
    string s;
    if (!getline(cin, s)) { cout << "\n"; exit(0); }
    return s;
}

bool readIntIn(const string& prompt, int lo, int hi, int& out) {
    string s = trimText(readLn(prompt));
    char* end = nullptr;
    long v = strtol(s.c_str(), &end, 10);
    if (s.empty() || *end != '\0' || v < lo || v > hi) {
        cout << "Please enter a number from " << lo << " to " << hi << ".\n";
        return false;
    }
    out = static_cast<int>(v);
    return true;
}

bool readDoubleIn(const string& prompt, double lo, double hi, double& out) {
    string s = trimText(readLn(prompt));
    char* end = nullptr;
    double v = strtod(s.c_str(), &end);
    if (s.empty() || *end != '\0' || v < lo || v > hi) {
        cout << "Please enter a number from " << lo << " to " << hi << ".\n";
        return false;
    }
    out = v;
    return true;
}

bool askYN(const string& prompt) {
    string a = lowerText(trimText(readLn(prompt + " (y/n): ")));
    return a == "y" || a == "yes";
}

void tutorBanner(const string& title) {
    cout << "\n==============================================\n"
         << "  " << title << "\n"
         << "==============================================\n";
}

// ---------------------------------------------------------------- role detection
// Reads the logged-in user's role from Session. It looks for a member called
// role, userRole or roleName (text or enum). If none is found it returns false.
enum class UserKind { Student, Tutor, Engineer, Admin, Unknown };

template <int N> struct Prio : Prio<N - 1> {};
template <> struct Prio<0> {};

inline string roleAsText(const string& r) { return r; }
inline string roleAsText(const char* r) { return string(r); }

// If your role is an enum, this is the order it is assumed to have. Change it here if yours differs.
template <typename E, typename = typename enable_if<is_enum<E>::value || is_integral<E>::value>::type>
string roleAsText(E r) {
    switch (static_cast<int>(r)) {
        case 0: return "student";
        case 1: return "tutor";
        case 2: return "engineer";
        case 3: return "admin";
        default: return "";
    }
}

template <typename S>
auto readRole(const S& s, string& out, Prio<3>) -> decltype((void)roleAsText(s.role), true) {
    out = roleAsText(s.role);
    return true;
}
template <typename S>
auto readRole(const S& s, string& out, Prio<2>) -> decltype((void)roleAsText(s.userRole), true) {
    out = roleAsText(s.userRole);
    return true;
}
template <typename S>
auto readRole(const S& s, string& out, Prio<1>) -> decltype((void)roleAsText(s.roleName), true) {
    out = roleAsText(s.roleName);
    return true;
}
template <typename S>
bool readRole(const S&, string&, Prio<0>) { return false; }

UserKind parseRole(const string& text) {
    string r = lowerText(trimText(text));
    if (r == "student")  return UserKind::Student;
    if (r == "tutor")    return UserKind::Tutor;
    if (r == "engineer") return UserKind::Engineer;
    if (r == "admin" || r == "administrator") return UserKind::Admin;
    return UserKind::Unknown;
}

// ---------------------------------------------------------------- verification status
// The verification text keeps the original wording ("CV Verified", "BG Checked", "Certified").
struct Verif { int cv = 0; int bg = 0; int skill = -1; }; // 0 none, 1 pending, 2 verified, 3 rejected

Verif parseVerif(const string& s) {
    Verif v;
    if (s.find("CV Verified") != string::npos) v.cv = 2;
    else if (s.find("CV Pending") != string::npos) v.cv = 1;
    else if (s.find("CV Rejected") != string::npos) v.cv = 3;
    if (s.find("BG Checked") != string::npos) v.bg = 2;
    else if (s.find("BG Pending") != string::npos) v.bg = 1;
    else if (s.find("BG Rejected") != string::npos) v.bg = 3;
    size_t p = s.find("Skill ");
    if (p != string::npos) v.skill = atoi(s.c_str() + p + 6);
    else if (s.find("Certified") != string::npos) v.skill = 100; // older sample data
    return v;
}

bool certifiedV(const Verif& v) { return v.cv == 2 && v.bg == 2 && v.skill >= PASS_SCORE; }

string buildVerif(const Verif& v) {
    vector<string> tokens;
    if (v.cv == 2) tokens.push_back("CV Verified");
    else if (v.cv == 1) tokens.push_back("CV Pending");
    else if (v.cv == 3) tokens.push_back("CV Rejected");
    if (v.bg == 2) tokens.push_back("BG Checked");
    else if (v.bg == 1) tokens.push_back("BG Pending");
    else if (v.bg == 3) tokens.push_back("BG Rejected");
    if (v.skill >= 0) tokens.push_back("Skill " + to_string(v.skill) + "%");
    if (certifiedV(v)) tokens.push_back("Certified");
    if (tokens.empty()) return "Unverified";
    string o;
    for (size_t i = 0; i < tokens.size(); ++i) o += (i ? ", " : "") + tokens[i];
    return o;
}

bool isCertified(const TutorProfile& t) { return certifiedV(parseVerif(t.verificationStatus)); }

string badgeOf(const TutorProfile& t) {
    Verif v = parseVerif(t.verificationStatus);
    if (certifiedV(v)) return "[CERTIFIED]";
    int n = (v.cv == 2 ? 1 : 0) + (v.bg == 2 ? 1 : 0) + (v.skill >= PASS_SCORE ? 1 : 0);
    return "[" + to_string(n) + "/3 checks]";
}

string checkWord(int s) {
    switch (s) {
        case 0:  return "Not submitted";
        case 1:  return "Pending review";
        case 2:  return "Verified";
        default: return "Rejected";
    }
}

// ---------------------------------------------------------------- data files
// ONLINE TUTOR: Seeds sample tutor profiles if data/tutors.txt does not exist
void ensureTutorSeedFile() {
    ifstream check("data/tutors.txt");
    if (check.good()) return;

    fs::create_directories("data");
    ofstream out("data/tutors.txt");
    out << "T1|Eng. Cruz|Calculus & Statics|CV Verified, Certified, BG Checked|Mon/Wed 4PM|150.00|14.4|3\n";
    out << "T2|Prof. Reyes|Circuits & Python|CV Verified, Certified, BG Checked|Tue/Thu 5PM|180.00|9.6|2\n";
}

// ONLINE TUTOR: Loads tutors from data/tutors.txt
vector<TutorProfile> loadTutors() {
    ensureTutorSeedFile();
    vector<TutorProfile> list;
    ifstream in("data/tutors.txt");
    string line;
    while (getline(in, line)) {
        if (line.empty()) continue;
        stringstream ss(line);
        TutorProfile t;
        string rateStr, sumStr, cntStr;
        getline(ss, t.id, '|');
        getline(ss, t.name, '|');
        getline(ss, t.specialty, '|');
        getline(ss, t.verificationStatus, '|');
        getline(ss, t.scheduleSlot, '|');
        getline(ss, rateStr, '|');
        getline(ss, sumStr, '|');
        getline(ss, cntStr, '|');
        getline(ss, t.owner, '|');   // optional 9th field (empty for older lines)
        if (!t.owner.empty() && t.owner.back() == '\r') t.owner.pop_back();
        t.hourlyRate = strtod(rateStr.c_str(), nullptr);
        t.ratingSum = strtod(sumStr.c_str(), nullptr);
        t.ratingCount = static_cast<int>(strtod(cntStr.c_str(), nullptr));
        list.push_back(t);
    }
    return list;
}

// ONLINE TUTOR: Saves updated tutor profiles/ratings back to data/tutors.txt
void saveTutors(const vector<TutorProfile>& list) {
    fs::create_directories("data");
    ofstream out("data/tutors.txt");
    for (const auto& t : list) {
        out << t.id << "|" << t.name << "|" << t.specialty << "|"
            << t.verificationStatus << "|" << t.scheduleSlot << "|"
            << fixed << setprecision(2) << t.hourlyRate << "|"
            << t.ratingSum << "|" << t.ratingCount << "|" << t.owner << "\n";
    }
}

vector<Booking> loadBookings() {
    vector<Booking> list;
    ifstream in("data/tutor_bookings.txt");
    string line;
    int n = 0;
    while (getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        vector<string> f = splitBar(line);
        if (f.size() < 5) continue;
        Booking b;
        b.no = ++n;
        b.student = f[0]; b.tutorId = f[1]; b.tutorName = f[2]; b.slot = f[3];
        b.amount = (f[4].rfind("PAID:", 0) == 0) ? strtod(f[4].c_str() + 5, nullptr) : strtod(f[4].c_str(), nullptr);
        if (f.size() > 5 && !f[5].empty()) b.status = f[5];
        if (f.size() > 6 && atoi(f[6].c_str()) > 0) b.hours = atoi(f[6].c_str());
        list.push_back(b);
    }
    return list;
}

void saveBookings(const vector<Booking>& list) {
    fs::create_directories("data");
    ofstream out("data/tutor_bookings.txt");
    for (const Booking& b : list) {
        out << b.student << "|" << b.tutorId << "|" << b.tutorName << "|" << b.slot << "|PAID:"
            << fixed << setprecision(2) << b.amount << "|" << b.status << "|" << b.hours << "\n";
    }
}

vector<ReviewEntry> loadReviews() {
    vector<ReviewEntry> list;
    ifstream in("data/tutor_reviews.txt");
    string line;
    while (getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        vector<string> f = splitBar(line);
        if (f.size() < 5) continue;
        ReviewEntry r;
        r.tutorId = f[0]; r.student = f[1];
        r.rating = strtod(f[2].c_str(), nullptr);
        r.bookingNo = atoi(f[3].c_str());
        r.comment = f[4];
        list.push_back(r);
    }
    return list;
}

void saveReviews(const vector<ReviewEntry>& list) {
    fs::create_directories("data");
    ofstream out("data/tutor_reviews.txt");
    for (const ReviewEntry& r : list) {
        out << r.tutorId << "|" << r.student << "|" << fixed << setprecision(1) << r.rating << "|"
            << r.bookingNo << "|" << r.comment << "\n";
    }
}

TutorStore loadAll() {
    TutorStore st;
    st.tutors = loadTutors();
    st.bookings = loadBookings();
    st.reviews = loadReviews();
    return st;
}

TutorProfile* findTutorById(TutorStore& st, const string& id) {
    for (auto& t : st.tutors) if (t.id == id) return &t;
    return nullptr;
}

TutorProfile* findTutorByOwner(TutorStore& st, const string& user) {
    for (auto& t : st.tutors) if (t.owner == user) return &t;
    return nullptr;
}

Booking* findBooking(TutorStore& st, int no) {
    for (auto& b : st.bookings) if (b.no == no) return &b;
    return nullptr;
}

bool hasReview(const TutorStore& st, int bookingNo) {
    for (const auto& r : st.reviews) if (r.bookingNo == bookingNo) return true;
    return false;
}

vector<string> splitSlots(const string& s) {
    vector<string> out;
    for (const string& part : splitBar(s, ';')) {
        string t = trimText(part);
        if (!t.empty()) out.push_back(t);
    }
    return out;
}

string joinSlots(const vector<string>& slots) {
    string o;
    for (size_t i = 0; i < slots.size(); ++i) o += (i ? "; " : "") + slots[i];
    return o;
}

string nextTutorId(const vector<TutorProfile>& list) {
    int maxN = 0;
    for (const auto& t : list)
        if (t.id.size() > 1 && t.id[0] == 'T') maxN = max(maxN, atoi(t.id.c_str() + 1));
    return "T" + to_string(maxN + 1);
}

// ---------------------------------------------------------------- display helpers
// ONLINE TUTOR: Displays tutor profiles, verification badges, ratings, and rates
void showTutors(const vector<TutorProfile>& list) {
    cout << "\n--- ONLINE TUTOR DIRECTORY ---\n";
    cout << "Platform commission: " << commissionText() << " of every booking (deducted from the tutor's payout)\n";
    if (list.empty()) { cout << "No tutors yet.\n"; return; }
    for (const auto& t : list) {
        double avgRating = (t.ratingCount > 0) ? (t.ratingSum / t.ratingCount) : 0.0;
        ostringstream rt;
        rt << fixed << setprecision(1) << avgRating;
        cout << "[" << t.id << "] " << t.name << " " << badgeOf(t) << " | Specialty: " << t.specialty
             << " | Rate: " << money(t.hourlyRate) << "/hr"
             << " | Slot: " << t.scheduleSlot
             << " | Rating: " << rt.str() << "/5.0 (" << t.ratingCount << ")\n";
        cout << "     Verification & Badges: " << t.verificationStatus << "\n";
        cout << "Platform commission: " << commissionText() << " of every booking (deducted from the tutor's payout)\n";
    }
}

void printBookings(const vector<const Booking*>& list, bool showStudent) {
    cout << "\n" << left << setw(5) << "No" << setw(showStudent ? 14 : 0) << (showStudent ? "Student" : "")
         << setw(20) << "Tutor" << setw(18) << "Slot" << setw(5) << "Hrs" << setw(14) << "Amount" << "Status\n";
    cout << string(showStudent ? 84 : 70, '-') << "\n";
    for (const Booking* b : list) {
        cout << setw(5) << b->no;
        if (showStudent) cout << setw(14) << fitText(b->student, 13);
        cout << setw(20) << fitText(b->tutorName, 19) << setw(18) << fitText(b->slot, 17)
             << setw(5) << b->hours << setw(14) << money(b->amount) << b->status << "\n";
    }
    cout << right;
}

// ---------------------------------------------------------------- skill questions
struct Question {
    const char* text;
    const char* options[4];
    char answer;           // 'A'..'D'
};

const Question TUTOR_QUIZ[] = {
    {"In Ohm's law, voltage V equals:",
     {"I / R", "I x R", "R / I", "I + R"}, 'B'},
    {"Normal stress is defined as:",
     {"Force x Area", "Area / Force", "Force / Area", "Force + Area"}, 'C'},
    {"The derivative of x^3 is:",
     {"x^2", "3x^2", "3x", "x^4 / 4"}, 'B'},
    {"Kinetic energy of a moving mass is:",
     {"m v", "(1/2) m v^2", "m v^2", "(1/2) m v"}, 'B'},
    {"L'Hopital's rule can be applied to limits of the form:",
     {"0/0 or infinity/infinity", "any limit", "only 1/0", "only polynomials"}, 'A'},
    {"Two 10 ohm resistors in parallel have an equivalent resistance of:",
     {"20 ohm", "10 ohm", "5 ohm", "2.5 ohm"}, 'C'}
};

// Runs the tutor credential quiz; returns the number of correct answers
int runTutorQuiz() {
    const int total = static_cast<int>(sizeof(TUTOR_QUIZ) / sizeof(TUTOR_QUIZ[0]));
    int correct = 0;
    for (int i = 0; i < total; ++i) {
        cout << "\nQ" << (i + 1) << "/" << total << ": " << TUTOR_QUIZ[i].text << "\n";
        for (int k = 0; k < 4; ++k)
            cout << "   " << static_cast<char>('A' + k) << ") " << TUTOR_QUIZ[i].options[k] << "\n";
        char pick = '?';
        while (true) {
            string a = trimText(readLn("Your answer (A-D): "));
            if (a.size() == 1 && toupper(static_cast<unsigned char>(a[0])) >= 'A' &&
                toupper(static_cast<unsigned char>(a[0])) <= 'D') {
                pick = static_cast<char>(toupper(static_cast<unsigned char>(a[0])));
                break;
            }
            cout << "Please type A, B, C or D.\n";
        }
        if (pick == TUTOR_QUIZ[i].answer) ++correct;
    }
    return correct;
}

// ============================================================================
//  CLIENT FEATURES (Student + Engineer)
// ============================================================================

// STUDENT: original quick skill self-assessment
void studentSkillCheck() {
    int ans = 0;
    cout << "\n[Skill Assessment] What is the derivative of x^2 with respect to x?\n";
    cout << "[1] x   [2] 2x   [3] x^3\n";
    if (!readIntIn("Answer: ", 1, 3, ans)) { cout << "Invalid answer choice.\n"; return; }
    if (ans == 2) {
        cout << "Correct! Recommended focus: Calculus / Differential Equations.\n";
    } else {
        cout << "Hint: Bring down the exponent (2x). Recommended tutor: T1 (Eng. Cruz).\n";
    }
}

// ENGINEER: professional-level check that recommends mentors for the topics you missed
struct ProQuestion { const char* text; const char* options[3]; int answer; const char* topic; };

void engineerSkillCheck(const TutorStore& st) {
    const ProQuestion qs[] = {
        {"A series RLC circuit at resonance has an impedance that is:",
         {"maximum", "purely resistive", "purely capacitive"}, 2, "Circuits"},
        {"Euler buckling load of a column is proportional to:",
         {"L", "1 / L^2", "L^2"}, 2, "Static"},
        {"The Nyquist sampling rate for a 4 kHz signal is:",
         {"4 kHz", "8 kHz", "2 kHz"}, 2, "Circuits"}
    };
    cout << "\n--- PROFESSIONAL KNOWLEDGE CHECK ---\n";
    vector<string> missed;
    int score = 0;
    for (const ProQuestion& q : qs) {
        cout << "\n" << q.text << "\n";
        for (int i = 0; i < 3; ++i) cout << "  [" << (i + 1) << "] " << q.options[i] << "\n";
        int ans = 0;
        while (!readIntIn("Answer: ", 1, 3, ans)) {}
        if (ans == q.answer) ++score;
        else if (find(missed.begin(), missed.end(), string(q.topic)) == missed.end()) missed.push_back(q.topic); // list each topic once
    }
    cout << "\nScore: " << score << "/3\n";
    if (missed.empty()) {
        cout << "Excellent. No gaps found. You can still book a mentor for design reviews.\n";
        return;
    }
    cout << "Suggested mentors for the topics you missed:\n";
    bool any = false;
    for (const string& topic : missed) {
        for (const auto& t : st.tutors) {
            if (isCertified(t) && lowerText(t.specialty).find(lowerText(topic)) != string::npos) {
                cout << "  [" << t.id << "] " << t.name << " - " << t.specialty << " (" << topic << ")\n";
                any = true;
            }
        }
    }
    if (!any) cout << "  No certified mentor matches those topics yet. Browse the directory for options.\n";
}

// Refunds for bookings a tutor declined while the student was away
void claimPendingRefunds(Session& me, TutorStore& st) {
    double total = 0.0;
    int count = 0;
    for (auto& b : st.bookings) {
        if (b.student == me.username && b.status == "DECLINED") {
            total += b.amount;
            b.status = "REFUNDED";
            ++count;
        }
    }
    if (count == 0) return;
    me.walletBalance += total;
    updateWalletBalance(me.username, me.walletBalance);
    saveBookings(st.bookings);
    cout << "\n[REFUND] " << count << " booking(s) were declined by the tutor. "
         << money(total) << " has been returned to your wallet.\n";
}

void clientBook(Session& me, TutorStore& st, int maxHours) {
    cout << "\nWallet balance: " << money(me.walletBalance) << "\n";
    showTutors(st.tutors);
    string id = trimText(readLn("Enter Tutor ID to book (e.g., T1): "));
    TutorProfile* t = findTutorById(st, id);
    if (t == nullptr) { cout << "Tutor ID not found.\n"; return; }
    if (t->owner == me.username) { cout << "You cannot book your own tutor profile.\n"; return; }
    if (!isCertified(*t)) {
        cout << "This tutor is not certified yet (needs CV, background check, and skill test). Please choose a [CERTIFIED] tutor.\n";
        return;
    }
    vector<string> slots = splitSlots(t->scheduleSlot);
    if (slots.empty()) { cout << "This tutor has no open schedule yet.\n"; return; }

    string slot = slots[0];
    if (slots.size() > 1) {
        cout << "Available slots:\n";
        for (size_t i = 0; i < slots.size(); ++i) cout << "  [" << (i + 1) << "] " << slots[i] << "\n";
        int pick = 0;
        if (!readIntIn("Choose a slot: ", 1, static_cast<int>(slots.size()), pick)) return;
        slot = slots[pick - 1];
    }

    int hours = 1;
    if (maxHours > 1 && !readIntIn("Hours (1-" + to_string(maxHours) + "): ", 1, maxHours, hours)) return;

    double total = t->hourlyRate * hours;
    if (me.walletBalance < total) {
        cout << "[PAYMENT] Insufficient wallet balance (" << money(me.walletBalance)
             << " < " << money(total) << ").\n";
        return;
    }
    cout << "\nSecure payment: " << money(total) << " (" << hours << " h x " << money(t->hourlyRate) << ")\n"
         << "The amount is held until you confirm the session is complete.\n";
         cout << "Admin commission (" << commissionText() << "): " << money(total * PLATFORM_FEE)
        << "  |  Tutor receives: " << money(total * (1.0 - PLATFORM_FEE)) << "\n";
    if (!askYN("Confirm payment")) { cout << "Payment cancelled.\n"; return; }

    me.walletBalance -= total;
    updateWalletBalance(me.username, me.walletBalance);

    Booking b;
    b.no = st.bookings.empty() ? 1 : st.bookings.back().no + 1;
    b.student = me.username;
    b.tutorId = t->id;
    b.tutorName = t->name;
    b.slot = slot;
    b.amount = total;
    b.hours = hours;
    b.status = "BOOKED";
    st.bookings.push_back(b);
    saveBookings(st.bookings);

    cout << "[BOOKING & PAYMENT] Booked " << t->name << " (" << slot << "). Paid " << money(total)
         << ". Booking #" << b.no << ".\n";
}

void clientBookings(Session& me, TutorStore& st, const string& noun) {
    while (true) {
        tutorBanner("MY " + noun + "S");
        vector<const Booking*> mine;
        for (const auto& b : st.bookings) if (b.student == me.username) mine.push_back(&b);
        if (mine.empty()) { cout << "Nothing booked yet.\n"; return; }
        printBookings(mine, false);
        cout << "\nWallet balance: " << money(me.walletBalance) << "\n";
        cout << "\n[1] Confirm a session is complete (releases payment to the tutor)\n"
             << "[2] Cancel a booked session (refund to your wallet)\n"
             << "[0] Back\n";
        int c = 0;
        if (!readIntIn("Choice: ", 0, 2, c)) continue;
        if (c == 0) return;

        int no = 0;
        if (!readIntIn("Booking number: ", 1, 1000000, no)) continue;
        Booking* b = findBooking(st, no);
        if (b == nullptr || b->student != me.username) { cout << "That is not one of your bookings.\n"; continue; }
        if (b->status != "BOOKED") { cout << "Only booked sessions can be changed (this one is " << b->status << ").\n"; continue; }

        if (c == 1) {
            b->status = "COMPLETED";
            saveBookings(st.bookings);
            cout << "[ok] Marked complete. Payment released to " << b->tutorName << ". You can now rate and review.\n";
        } else {
            b->status = "CANCELLED";
            me.walletBalance += b->amount;
            updateWalletBalance(me.username, me.walletBalance);
            saveBookings(st.bookings);
            cout << "[ok] Cancelled. " << money(b->amount) << " refunded to your wallet.\n";
        }
    }
}

void clientReview(Session& me, TutorStore& st) {
    vector<const Booking*> eligible;
    for (const auto& b : st.bookings) {
        if (b.student == me.username && (b.status == "COMPLETED" || b.status == "PAIDOUT") && !hasReview(st, b.no))
            eligible.push_back(&b);
    }
    if (eligible.empty()) {
        cout << "\nNothing to review yet. You can review a session after you confirm it as complete.\n";
        return;
    }
    cout << "\nSessions you can review:";
    printBookings(eligible, false);
    int no = 0;
    if (!readIntIn("Booking number to review (0 = cancel): ", 0, 1000000, no) || no == 0) return;
    Booking* b = findBooking(st, no);
    bool ok = false;
    for (const Booking* e : eligible) if (e->no == no) ok = true;
    if (b == nullptr || !ok) { cout << "That booking cannot be reviewed.\n"; return; }

    double score = 0.0;
    if (!readDoubleIn("Rating (1.0 to 5.0): ", 1.0, 5.0, score)) return;
    string comment = cleanField(readLn("Short comment: "));

    TutorProfile* t = findTutorById(st, b->tutorId);
    if (t != nullptr) {
        t->ratingSum += score;
        t->ratingCount += 1;
        saveTutors(st.tutors);
    }
    ReviewEntry r;
    r.tutorId = b->tutorId; r.student = me.username; r.rating = score; r.bookingNo = b->no; r.comment = comment;
    st.reviews.push_back(r);
    saveReviews(st.reviews);
    cout << "[RATINGS] Thank you! Rating recorded.\n";
}

// STUDENT view
void studentTutorHub(Session& me, TutorStore& st) {
    claimPendingRefunds(me, st);
    int choice = -1;
    while (choice != 0) {
        tutorBanner("STUDENT TUTORING HUB  -  " + me.username);
        cout << "Wallet balance: " << money(me.walletBalance) << "\n\n";
        cout << "[1] Browse Tutors (Profiles, Verifications, Ratings & Slots)\n";
        cout << "[2] Quick Skill Self-Assessment Check\n";
        cout << "[3] Book Tutor Slot & Pay via Wallet (1 hour)\n";
        cout << "[4] My Bookings (confirm complete / cancel)\n";
        cout << "[5] Rate & Review a Tutor\n";
        cout << "[0] Back to Dashboard\n";
        if (!readIntIn("Choice: ", 0, 5, choice)) { choice = -1; continue; }
        switch (choice) {
            case 1: showTutors(st.tutors); break;
            case 2: studentSkillCheck(); break;
            case 3: clientBook(me, st, 1); break;
            case 4: clientBookings(me, st, "BOOKING"); break;
            case 5: clientReview(me, st); break;
            default: break;
        }
    }
}

// ENGINEER view
void engineerTutorHub(Session& me, TutorStore& st) {
    claimPendingRefunds(me, st);
    int choice = -1;
    while (choice != 0) {
        tutorBanner("ENGINEER MENTORING HUB  -  " + me.username);
        cout << "Wallet balance: " << money(me.walletBalance) << "\n\n";
        cout << "[1] Browse Expert Tutors & Mentors\n";
        cout << "[2] Professional Knowledge Check (finds mentors for your gaps)\n";
        cout << "[3] Book a Consultation (1-4 hours) & Pay via Wallet\n";
        cout << "[4] My Consultations (confirm complete / cancel)\n";
        cout << "[5] Rate & Review a Mentor\n";
        cout << "[0] Back to Dashboard\n";
        if (!readIntIn("Choice: ", 0, 5, choice)) { choice = -1; continue; }
        switch (choice) {
            case 1: showTutors(st.tutors); break;
            case 2: engineerSkillCheck(st); break;
            case 3: clientBook(me, st, 4); break;
            case 4: clientBookings(me, st, "CONSULTATION"); break;
            case 5: clientReview(me, st); break;
            default: break;
        }
    }
}

// ============================================================================
//  TUTOR FEATURES
// ============================================================================

void tutorProfileEdit(TutorStore& st, const string& user, bool firstTime) {
    tutorBanner(firstTime ? "CREATE YOUR TUTOR PROFILE" : "EDIT TUTOR PROFILE");
    TutorProfile* existing = findTutorByOwner(st, user);
    TutorProfile t;
    if (existing != nullptr) t = *existing;
    else {
        t.id = nextTutorId(st.tutors);
        t.owner = user;
        t.verificationStatus = "Unverified";
        t.scheduleSlot = "";
    }

    string v;
    do {
        v = cleanField(readLn("Display name" + (t.name.empty() ? string("") : " [" + t.name + "]") + ": "));
        if (v.empty()) v = t.name;
    } while (v.empty());
    t.name = v;
    do {
        v = cleanField(readLn("Specialty (e.g. Calculus & Statics)" + (t.specialty.empty() ? string("") : " [" + t.specialty + "]") + ": "));
        if (v.empty()) v = t.specialty;
    } while (v.empty());
    t.specialty = v;

    while (true) {
        string s = trimText(readLn("Hourly rate in PHP" + (t.hourlyRate > 0 ? " [" + money(t.hourlyRate) + "]" : string("")) + ": "));
        if (s.empty() && t.hourlyRate > 0) break;
        char* end = nullptr;
        double r = strtod(s.c_str(), &end);
        if (!s.empty() && *end == '\0' && r >= 50 && r <= 10000) { t.hourlyRate = r; break; }
        cout << "Please enter a rate between 50 and 10000.\n";
    }

    if (t.scheduleSlot.empty()) {
        v = cleanField(readLn("Schedule slots separated by ';' (e.g. Mon 4PM; Wed 4PM): "));
        t.scheduleSlot = v.empty() ? "To be announced" : v;
    }

    if (existing != nullptr) *existing = t;
    else st.tutors.push_back(t);
    saveTutors(st.tutors);
    cout << "[ok] Profile saved" << (firstTime ? ". Next, open 'Verification & badge' so students can book you." : ".") << "\n";
}

void tutorProfileView(const TutorStore& st, const TutorProfile& t) {
    cout << "\n--- MY TUTOR PROFILE ---\n";
    cout << "ID            : " << t.id << "\n";
    cout << "Name          : " << t.name << " " << badgeOf(t) << "\n";
    cout << "Specialty     : " << t.specialty << "\n";
    cout << "Hourly rate   : " << money(t.hourlyRate) << "\n";
    cout << "Schedule      : " << t.scheduleSlot << "\n";
    cout << "Verification  : " << t.verificationStatus << "\n";
    double avg = (t.ratingCount > 0) ? t.ratingSum / t.ratingCount : 0.0;
    ostringstream rt;
    rt << fixed << setprecision(1) << avg;
    cout << "Rating        : " << rt.str() << "/5.0 (" << t.ratingCount << " reviews)\n";
    (void)st;
}

void tutorVerificationCenter(TutorStore& st, const string& user) {
    while (true) {
        TutorProfile* t = findTutorByOwner(st, user);
        if (t == nullptr) return;
        Verif v = parseVerif(t->verificationStatus);
        tutorBanner("VERIFICATION & CERTIFICATION BADGE");
        cout << "Badge status   : " << badgeOf(*t) << "\n\n";
        cout << "1. Resume / CV             : " << checkWord(v.cv) << "\n";
        cout << "2. Background verification : " << checkWord(v.bg) << "\n";
        cout << "3. Skill assessment        : "
             << (v.skill < 0 ? string("Not taken")
                             : to_string(v.skill) + "% " + (v.skill >= PASS_SCORE ? "(passed)" : "(need " + to_string(PASS_SCORE) + "%)")) << "\n";
        cout << "\nYou receive the [CERTIFIED] badge when all three are complete. Only certified tutors can be booked.\n";
        cout << "\n[1] Submit resume / CV\n[2] Request background verification\n[3] Take skill assessment\n[0] Back\n";
        int c = 0;
        if (!readIntIn("Choice: ", 0, 3, c)) continue;
        if (c == 0) return;

        if (c == 1) {
            if (v.cv == 1 || v.cv == 2) { cout << "Your CV is already " << (v.cv == 1 ? "waiting for review." : "verified.") << "\n"; continue; }
            string ref = cleanField(readLn("CV file name or link (e.g. my_cv.pdf): "));
            if (ref.empty()) { cout << "Nothing submitted.\n"; continue; }
            v.cv = 1;
            t->verificationStatus = buildVerif(v);
            saveTutors(st.tutors);
            cout << "[ok] CV submitted. An admin will review it.\n";
        } else if (c == 2) {
            if (v.bg == 1 || v.bg == 2) { cout << "Background check is already " << (v.bg == 1 ? "pending." : "verified.") << "\n"; continue; }
            cout << "A background check confirms your identity and eligibility to tutor.\n";
            if (!askYN("Do you consent to a background check")) continue;
            v.bg = 1;
            t->verificationStatus = buildVerif(v);
            saveTutors(st.tutors);
            cout << "[ok] Request sent. An admin will complete the verification.\n";
        } else {
            tutorBanner("SKILL ASSESSMENT (" + to_string(PASS_SCORE) + "% to pass)");
            int total = static_cast<int>(sizeof(TUTOR_QUIZ) / sizeof(TUTOR_QUIZ[0]));
            int right = runTutorQuiz();
            v.skill = right * 100 / total;
            t->verificationStatus = buildVerif(v);
            saveTutors(st.tutors);
            cout << "\nScore: " << right << "/" << total << " = " << v.skill << "%  -> "
                 << (v.skill >= PASS_SCORE ? "PASSED" : "not passed. You can retake it anytime.") << "\n";
        }
    }
}

void tutorScheduleMenu(TutorStore& st, const string& user) {
    while (true) {
        TutorProfile* t = findTutorByOwner(st, user);
        if (t == nullptr) return;
        vector<string> slots = splitSlots(t->scheduleSlot);
        tutorBanner("MY SCHEDULE");
        if (slots.empty()) cout << "No slots yet. Students cannot book you until you add some.\n";
        for (size_t i = 0; i < slots.size(); ++i) cout << "  [" << (i + 1) << "] " << slots[i] << "\n";
        cout << "\n[1] Add a slot (e.g. Fri 3PM)\n[2] Remove a slot\n[0] Back\n";
        int c = 0;
        if (!readIntIn("Choice: ", 0, 2, c)) continue;
        if (c == 0) return;
        if (c == 1) {
            string s = cleanField(readLn("New slot (day and time): "));
            s.erase(remove(s.begin(), s.end(), ';'), s.end());
            if (s.empty()) continue;
            slots.push_back(s);
        } else {
            if (slots.empty()) continue;
            int n = 0;
            if (!readIntIn("Slot number to remove: ", 1, static_cast<int>(slots.size()), n)) continue;
            slots.erase(slots.begin() + (n - 1));
        }
        t->scheduleSlot = slots.empty() ? "To be announced" : joinSlots(slots);
        if (slots.empty()) t->scheduleSlot = "";
        saveTutors(st.tutors);
        cout << "[ok] Schedule updated.\n";
    }
}

void tutorIncomingBookings(TutorStore& st, const string& user) {
    while (true) {
        TutorProfile* t = findTutorByOwner(st, user);
        if (t == nullptr) return;
        tutorBanner("INCOMING BOOKINGS");
        vector<const Booking*> mine;
        for (const auto& b : st.bookings) if (b.tutorId == t->id) mine.push_back(&b);
        if (mine.empty()) { cout << "No bookings yet.\n"; return; }
        printBookings(mine, true);
        cout << "\n[1] Decline a booked session (student is refunded)\n[0] Back\n";
        int c = 0;
        if (!readIntIn("Choice: ", 0, 1, c)) continue;
        if (c == 0) return;
        int no = 0;
        if (!readIntIn("Booking number: ", 1, 1000000, no)) continue;
        Booking* b = findBooking(st, no);
        if (b == nullptr || b->tutorId != t->id) { cout << "That is not one of your bookings.\n"; continue; }
        if (b->status != "BOOKED") { cout << "Only booked sessions can be declined.\n"; continue; }
        b->status = "DECLINED";
        saveBookings(st.bookings);
        cout << "[ok] Declined. " << b->student << " will be refunded " << money(b->amount) << " the next time they open Online Tutor.\n";
    }
}

void tutorEarnings(Session& me, TutorStore& st) {
    while (true) {
        TutorProfile* t = findTutorByOwner(st, me.username);
        if (t == nullptr) return;
        double held = 0, ready = 0, paid = 0;
        for (const auto& b : st.bookings) {
            if (b.tutorId != t->id) continue;
            if (b.status == "BOOKED") held += b.amount;
            else if (b.status == "COMPLETED") ready += b.amount;
            else if (b.status == "PAIDOUT") paid += b.amount;
        }
        tutorBanner("EARNINGS & PAYOUT");
        cout << "Wallet balance                   : " << money(me.walletBalance) << "\n";
        cout << "Held until student confirms      : " << money(held) << "\n";
        cout << "Ready to withdraw (gross)        : " << money(ready) << "\n";
        cout << "Platform commission (" << commissionText() << ")       : " << money(ready * PLATFORM_FEE) << "\n";
        cout << "Ready to withdraw (net)          : " << money(ready * (1.0 - PLATFORM_FEE)) << "\n";
        cout << "Already paid out (net, all time) : " << money(paid * (1.0 - PLATFORM_FEE)) << "\n";
        cout << "\n[1] Withdraw net earnings to my wallet\n[0] Back\n";
        int c = 0;
        if (!readIntIn("Choice: ", 0, 1, c)) continue;
        if (c == 0) return;
        if (ready <= 0.0) { cout << "Nothing to withdraw yet.\n"; continue; }
        double net = ready * (1.0 - PLATFORM_FEE);
        for (auto& b : st.bookings) if (b.tutorId == t->id && b.status == "COMPLETED") b.status = "PAIDOUT";
        me.walletBalance += net;
        updateWalletBalance(me.username, me.walletBalance);
        saveBookings(st.bookings);
        cout << "[PAYOUT] " << money(net) << " added to your wallet.\n";
    }
}

void tutorReviewsMenu(const TutorStore& st, const TutorProfile& t) {
    tutorBanner("MY RATINGS & REVIEWS");
    double avg = (t.ratingCount > 0) ? t.ratingSum / t.ratingCount : 0.0;
    ostringstream rt;
    rt << fixed << setprecision(1) << avg;
    cout << "Average rating: " << rt.str() << "/5.0 (" << t.ratingCount << ")\n\n";
    int n = 0;
    for (const auto& r : st.reviews) {
        if (r.tutorId != t.id) continue;
        ostringstream sc;
        sc << fixed << setprecision(1) << r.rating;
        cout << "  " << sc.str() << "/5  " << r.student << ": " << r.comment << "\n";
        ++n;
    }
    if (n == 0) cout << "  No written reviews yet. Complete sessions to earn ratings.\n";
}

// TUTOR view
void tutorTutorHub(Session& me, TutorStore& st) {
    if (findTutorByOwner(st, me.username) == nullptr) {
        cout << "\nWelcome, tutor! Let's set up your public tutor profile first.\n";
        tutorProfileEdit(st, me.username, true);
    }
    int choice = -1;
    while (choice != 0) {
        TutorProfile* t = findTutorByOwner(st, me.username);
        tutorBanner("TUTOR DASHBOARD  -  " + (t ? t->name : me.username) + "  " + (t ? badgeOf(*t) : string("")));
        cout << "[1] My Tutor Profile (view / edit)\n";
        cout << "[2] Verification & Certification Badge (CV, background, skill test)\n";
        cout << "[3] My Schedule Slots\n";
        cout << "[4] Incoming Bookings\n";
        cout << "[5] Earnings & Payout to Wallet\n";
        cout << "[6] My Ratings & Reviews\n";
        cout << "[0] Back to Dashboard\n";
        if (!readIntIn("Choice: ", 0, 6, choice)) { choice = -1; continue; }
        switch (choice) {
            case 1:
                if (t) tutorProfileView(st, *t);
                if (askYN("Edit your profile")) tutorProfileEdit(st, me.username, false);
                break;
            case 2: tutorVerificationCenter(st, me.username); break;
            case 3: tutorScheduleMenu(st, me.username); break;
            case 4: tutorIncomingBookings(st, me.username); break;
            case 5: tutorEarnings(me, st); break;
            case 6: if (t) tutorReviewsMenu(st, *t); break;
            default: break;
        }
    }
}

// ============================================================================
//  ADMIN FEATURES
// ============================================================================

void adminReviewVerifications(TutorStore& st) {
    tutorBanner("REVIEW TUTOR VERIFICATIONS");
    bool any = false;
    for (auto& t : st.tutors) {
        Verif v = parseVerif(t.verificationStatus);
        bool changed = false; // only rewrite the text of tutors the admin actually decided on
        for (int pass = 0; pass < 2; ++pass) {
            int& status = (pass == 0) ? v.cv : v.bg;
            if (status != 1) continue;
            any = true;
            cout << "\nTutor: " << t.name << " (" << (t.owner.empty() ? t.id : t.owner) << ")\n";
            cout << (pass == 0 ? "Resume/CV submitted for review.\n" : "Background verification requested (consent given).\n");
            string a = lowerText(trimText(readLn("[A]pprove, [R]eject, [S]kip: ")));
            if (a == "a") { status = 2; changed = true; cout << "[ok] Approved.\n"; }
            else if (a == "r") { status = 3; changed = true; cout << "[ok] Rejected. The tutor can resubmit.\n"; }
            else cout << "Skipped.\n";
        }
        if (changed) t.verificationStatus = buildVerif(v);
    }
    if (!any) cout << "No pending verifications.\n";
    saveTutors(st.tutors);
}

void adminPaymentsOverview(const TutorStore& st) {
    tutorBanner("BOOKINGS & PAYMENTS OVERVIEW");
    if (st.bookings.empty()) { cout << "No bookings yet.\n"; return; }
    vector<const Booking*> all;
    double held = 0, ready = 0, paid = 0, refundPending = 0, refunded = 0;
    for (const auto& b : st.bookings) {
        all.push_back(&b);
        if (b.status == "BOOKED") held += b.amount;
        else if (b.status == "COMPLETED") ready += b.amount;
        else if (b.status == "PAIDOUT") paid += b.amount;
        else if (b.status == "DECLINED") refundPending += b.amount;
        else refunded += b.amount;
    }
    printBookings(all, true);
    cout << "\n  Held (booked)                : " << money(held) << "\n";
    cout << "  Completed, awaiting payout   : " << money(ready) << "\n";
    cout << "  Paid out to tutors (gross)   : " << money(paid) << "\n";
    cout << "  Admin commission earned (" << commissionText() << ") : " << money(paid * PLATFORM_FEE) << "\n";
    cout << "  Refunds waiting for students : " << money(refundPending) << "\n";
    cout << "  Refunded                     : " << money(refunded) << "\n";
}

// ADMIN view
void adminTutorHub(Session& me, TutorStore& st) {
    int choice = -1;
    while (choice != 0) {
        tutorBanner("TUTOR ADMINISTRATION  -  " + me.username);
        cout << "Admin commission: " << commissionText() << " of every tutor booking\n";
        int pending = 0;
        for (const auto& t : st.tutors) {
            Verif v = parseVerif(t.verificationStatus);
            if (v.cv == 1) ++pending;
            if (v.bg == 1) ++pending;
        }
        cout << "[1] Review Tutor Verifications (" << pending << " pending)\n";
        cout << "[2] Tutor Directory & Badges\n";
        cout << "[3] Bookings & Payments Overview\n";
        cout << "[0] Back to Dashboard\n";
        if (!readIntIn("Choice: ", 0, 3, choice)) { choice = -1; continue; }
        switch (choice) {
            case 1: adminReviewVerifications(st); break;
            case 2: showTutors(st.tutors); break;
            case 3: adminPaymentsOverview(st); break;
            default: break;
        }
    }
}

} // namespace

// ============================================================================
//  TEAM COLLABORATION & MESSAGING PLATFORM (v2)
//  Workspaces : named team workspaces with members, task board (To Do / In Progress /
//               Done), priorities, assignees, due dates, notes and an activity log
//  Messaging  : PRIVATE direct messages, group chats with member lists, unread counters,
//               full chat history, message search
//  Data files (all in data/):
//    team_workspaces.txt  name|owner|members          (members "*" = public to everyone)
//    team_items.txt       id|workspace|time|author|kind|assignee|status|priority|due|text
//    chat_messages.txt    id|time|type(D/G)|sender|target|text
//    chat_groups.txt      name|creator|members
//    chat_read.txt        user|conversation|lastReadId
//  Old data/workspace.txt and data/messages.txt are imported automatically the first time.
// ============================================================================
namespace { // Private helpers for team collaboration and messaging

const char* WS_SPACES_FILE  = "data/team_workspaces.txt";
const char* WS_ITEMS_FILE   = "data/team_items.txt";
const char* CHAT_MSG_FILE   = "data/chat_messages.txt";
const char* CHAT_GROUP_FILE = "data/chat_groups.txt";
const char* CHAT_READ_FILE  = "data/chat_read.txt";
const char* LEGACY_WS_FILE  = "data/workspace.txt";
const char* LEGACY_MSG_FILE = "data/messages.txt";

// ---------------------------------------------------------------- shared helpers
string commsStamp() {
    time_t t = time(nullptr);
    char buf[32];
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", localtime(&t));
    return string(buf);
}

void commsBanner(const string& title) {
    cout << "\n==============================================\n"
         << "  " << title << "\n"
         << "==============================================\n";
}

bool sameUser(const string& a, const string& b) { return lowerText(a) == lowerText(b); }

// Usernames, workspace names and group names: letters, digits, '_' or '-', up to 20 characters
bool commsValidName(const string& s) {
    if (s.empty() || s.size() > 20) return false;
    for (char c : s) {
        if (!isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-') return false;
    }
    return true;
}

vector<string> commsSplitList(const string& s) {
    vector<string> out;
    for (const string& part : splitBar(s, ',')) {
        string t = trimText(part);
        if (!t.empty()) out.push_back(t);
    }
    return out;
}

string commsJoinList(const vector<string>& v, const string& sep) {
    string o;
    for (size_t i = 0; i < v.size(); ++i) o += (i ? sep : string("")) + v[i];
    return o;
}

bool commsHas(const vector<string>& v, const string& user) {
    for (const string& x : v) if (sameUser(x, user)) return true;
    return false;
}

void commsRemove(vector<string>& v, const string& user) {
    v.erase(remove_if(v.begin(), v.end(), [&](const string& x) { return sameUser(x, user); }), v.end());
}

string commsDash(const string& s) { return s.empty() ? string("-") : s; }

// Looks up a registered account in data/users.txt (ignores upper/lower case).
// Returns the exact username saved at sign-up, or "" if no such account exists.
string findAccount(const string& name) {
    string wanted = lowerText(trimText(name));
    if (wanted.empty() || wanted.find(',') != string::npos) return "";
    ifstream in("data/users.txt");
    string line;
    while (getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        string stored = splitBar(line)[0];
        if (lowerText(stored) == wanted) return stored;
    }
    return "";
}
// ============================================================================
//  TEAM COLLABORATION: data
// ============================================================================
struct WsSpace {
    string name, owner;
    vector<string> members;   // "*" in the list = public workspace
};

struct WsItem {
    int id = 0;
    string ws, stamp, author, kind;   // kind: TASK, NOTE or LOG
    string assignee = "-", status = "-", priority = "-", due = "-";
    string text;
};

bool wsPublic(const WsSpace& s) { return commsHas(s.members, "*"); }
bool wsMember(const WsSpace& s, const string& user) { return wsPublic(s) || commsHas(s.members, user); }

vector<WsSpace> wsLoadSpaces() {
    vector<WsSpace> out;
    ifstream in(WS_SPACES_FILE);
    string line;
    while (getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        vector<string> f = splitBar(line);
        if (f.size() < 3) continue;
        WsSpace s;
        s.name = f[0]; s.owner = f[1]; s.members = commsSplitList(f[2]);
        out.push_back(s);
    }
    return out;
}

void wsSaveSpaces(const vector<WsSpace>& list) {
    fs::create_directories("data");
    ofstream out(WS_SPACES_FILE);
    for (const auto& s : list) out << s.name << "|" << s.owner << "|" << commsJoinList(s.members, ",") << "\n";
}

vector<WsItem> wsLoadItems() {
    vector<WsItem> out;
    ifstream in(WS_ITEMS_FILE);
    string line;
    while (getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        vector<string> f = splitBar(line);
        if (f.size() < 10) continue;
        WsItem it;
        it.id = atoi(f[0].c_str());
        it.ws = f[1]; it.stamp = f[2]; it.author = f[3]; it.kind = f[4];
        it.assignee = f[5]; it.status = f[6]; it.priority = f[7]; it.due = f[8]; it.text = f[9];
        out.push_back(it);
    }
    return out;
}

void wsSaveItems(const vector<WsItem>& list) {
    fs::create_directories("data");
    ofstream out(WS_ITEMS_FILE);
    for (const auto& it : list) {
        out << it.id << "|" << it.ws << "|" << it.stamp << "|" << it.author << "|" << it.kind << "|"
            << it.assignee << "|" << it.status << "|" << it.priority << "|" << it.due << "|" << it.text << "\n";
    }
}

int wsNextItemId(const vector<WsItem>& items) {
    int m = 0;
    for (const auto& it : items) if (it.id > m) m = it.id;
    return m + 1;
}

// Adds an automatic activity-log line to a workspace
void wsLog(vector<WsItem>& items, const string& ws, const string& who, const string& text) {
    WsItem it;
    it.id = wsNextItemId(items);
    it.ws = ws; it.stamp = commsStamp(); it.author = who; it.kind = "LOG"; it.text = text;
    items.push_back(it);
}

WsSpace* wsFind(vector<WsSpace>& spaces, const string& name) {
    for (auto& s : spaces) if (sameUser(s.name, name)) return &s;
    return nullptr;
}

int wsOpenTaskCount(const vector<WsItem>& items, const string& ws) {
    int n = 0;
    for (const auto& it : items) if (it.ws == ws && it.kind == "TASK" && it.status != "DONE") ++n;
    return n;
}

// Open tasks assigned to a user across the workspaces they belong to
int wsTasksFor(const string& user) {
    vector<WsSpace> spaces = wsLoadSpaces();
    vector<WsItem> items = wsLoadItems();
    int n = 0;
    for (const auto& it : items) {
        if (it.kind != "TASK" || it.status == "DONE" || !sameUser(it.assignee, user)) continue;
        for (const auto& s : spaces) if (s.name == it.ws && wsMember(s, user)) { ++n; break; }
    }
    return n;
}

string wsStatusLabel(const string& st) {
    if (st == "TODO")  return "TO DO";
    if (st == "DOING") return "IN PROGRESS";
    if (st == "DONE")  return "DONE";
    return st;
}

// TEAM COLLABORATION: Prints the workspace board (tasks by status + recent updates)
void wsPrintBoard(const WsSpace& sp, const vector<WsItem>& items) {
    commsBanner("WORKSPACE: " + sp.name);
    cout << "Owner   : " << sp.owner << "\n";
    cout << "Members : " << (wsPublic(sp) ? string("Everyone (public workspace)") : commsJoinList(sp.members, ", ")) << "\n";

    const char* statuses[3] = {"TODO", "DOING", "DONE"};
    const char* priorities[3] = {"HIGH", "MED", "LOW"};
    int totalTasks = 0;
    for (int s = 0; s < 3; ++s) {
        int count = 0;
        for (const auto& it : items) if (it.ws == sp.name && it.kind == "TASK" && it.status == statuses[s]) ++count;
        cout << "\n-- " << wsStatusLabel(statuses[s]) << " (" << count << ") --\n";
        totalTasks += count;
        for (int p = 0; p < 3; ++p) {
            for (const auto& it : items) {
                if (it.ws != sp.name || it.kind != "TASK" || it.status != statuses[s] || it.priority != priorities[p]) continue;
                cout << "  #" << it.id << " [" << it.priority << "] " << it.text
                     << " | to: " << it.assignee << " | due: " << it.due << " | by " << it.author << "\n";
            }
        }
    }
    if (totalTasks == 0) cout << "\n(No tasks yet. Add one to get the team moving.)\n";

    cout << "\n-- RECENT UPDATES --\n";
    vector<const WsItem*> feed;
    for (const auto& it : items) if (it.ws == sp.name && (it.kind == "NOTE" || it.kind == "LOG")) feed.push_back(&it);
    if (feed.empty()) cout << "  (nothing posted yet)\n";
    size_t start = feed.size() > 10 ? feed.size() - 10 : 0;
    for (size_t i = start; i < feed.size(); ++i) {
        const WsItem& it = *feed[i];
        if (it.kind == "LOG") cout << "  [" << it.stamp << "] * " << it.text << "\n";
        else                  cout << "  [" << it.stamp << "] " << it.author << ": " << it.text << "\n";
    }
}

// TEAM COLLABORATION: Adds a task with assignee, priority and due date
void wsAddTask(const WsSpace& sp, const string& user) {
    string title = cleanField(readLn("Task title: "));
    if (title.empty()) { cout << "[TEAM COLLABORATION] Task title cannot be empty.\n"; return; }
    string assignee = trimText(readLn("Assign to (username, blank = anyone): "));
    if (!assignee.empty()) {
        string real = findAccount(assignee);
        if (real.empty()) { cout << "[TEAM COLLABORATION] No account named '" << assignee << "' exists.\n"; return; }
        assignee = real;
        if (!wsPublic(sp) && !commsHas(sp.members, assignee)) {
            cout << "[TEAM COLLABORATION] " << assignee << " is not a member of this workspace. Add them first.\n";
            return;
        }
    }
    int pr = 2;
    cout << "Priority: [1] High  [2] Medium  [3] Low\n";
    if (!readIntIn("Choice: ", 1, 3, pr)) return;
    string due = cleanField(readLn("Due date (e.g. 2026-12-01, blank = none): "));
    if (due.size() > 12) due = due.substr(0, 12);

    vector<WsItem> items = wsLoadItems();
    WsItem it;
    it.id = wsNextItemId(items);
    it.ws = sp.name; it.stamp = commsStamp(); it.author = user; it.kind = "TASK";
    it.assignee = commsDash(assignee); it.status = "TODO";
    it.priority = (pr == 1) ? "HIGH" : (pr == 2) ? "MED" : "LOW";
    it.due = commsDash(due); it.text = title;
    items.push_back(it);
    wsLog(items, sp.name, user, user + " added task #" + to_string(it.id) + ": " + title);
    wsSaveItems(items);
    cout << "[TEAM COLLABORATION] Task #" << it.id << " added.\n";
}

// TEAM COLLABORATION: Posts a note / update to the workspace feed
void wsPostNote(const WsSpace& sp, const string& user) {
    string text = cleanField(readLn("Update for the team: "));
    if (text.empty()) { cout << "[TEAM COLLABORATION] Entry cannot be empty.\n"; return; }
    if (text.size() > 300) text = text.substr(0, 300);
    vector<WsItem> items = wsLoadItems();
    WsItem it;
    it.id = wsNextItemId(items);
    it.ws = sp.name; it.stamp = commsStamp(); it.author = user; it.kind = "NOTE"; it.text = text;
    items.push_back(it);
    wsSaveItems(items);
    cout << "[TEAM COLLABORATION] Posted to " << sp.name << ".\n";
}

// TEAM COLLABORATION: Moves a task between To Do / In Progress / Done
void wsUpdateStatus(const WsSpace& sp, const string& user) {
    int id = 0;
    if (!readIntIn("Task number (#): ", 1, 1000000, id)) return;
    vector<WsItem> items = wsLoadItems();
    WsItem* task = nullptr;
    for (auto& it : items) if (it.id == id && it.ws == sp.name && it.kind == "TASK") task = &it;
    if (task == nullptr) { cout << "No such task in this workspace.\n"; return; }
    if (!(sameUser(task->author, user) || sameUser(task->assignee, user) || sameUser(sp.owner, user) ||
          task->assignee == "-")) {
        cout << "Only the task's author, its assignee, or the workspace owner can change it.\n";
        return;
    }
    cout << "Task #" << task->id << ": " << task->text << "  (now " << wsStatusLabel(task->status) << ")\n";
    cout << "Move to: [1] To Do  [2] In Progress  [3] Done\n";
    int c = 0;
    if (!readIntIn("Choice: ", 1, 3, c)) return;
    task->status = (c == 1) ? "TODO" : (c == 2) ? "DOING" : "DONE";
    string text = task->text;
    wsLog(items, sp.name, user, user + " moved task #" + to_string(id) + " to " + wsStatusLabel(task->status));
    wsSaveItems(items);
    cout << "[ok] Task #" << id << " is now " << wsStatusLabel(c == 1 ? "TODO" : c == 2 ? "DOING" : "DONE") << ".\n";
}

// TEAM COLLABORATION: Deletes a task or note (author or workspace owner only)
void wsDeleteItem(const WsSpace& sp, const string& user) {
    int id = 0;
    if (!readIntIn("Task/note number (#) to delete: ", 1, 1000000, id)) return;
    vector<WsItem> items = wsLoadItems();
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].id != id || items[i].ws != sp.name || items[i].kind == "LOG") continue;
        if (!(sameUser(items[i].author, user) || sameUser(sp.owner, user))) {
            cout << "Only the author or the workspace owner can delete this.\n";
            return;
        }
        if (!askYN("Delete #" + to_string(id) + " (" + fitText(items[i].text, 30) + ")")) return;
        items.erase(items.begin() + static_cast<long>(i));
        wsSaveItems(items);
        cout << "[ok] Deleted.\n";
        return;
    }
    cout << "No such task or note in this workspace.\n";
}

// TEAM COLLABORATION: Owner tools - add/remove members, delete the workspace
// Returns true if the workspace was deleted (so the caller leaves it)
bool wsManageMembers(const string& wsName, const string& user) {
    while (true) {
        vector<WsSpace> spaces = wsLoadSpaces();
        WsSpace* sp = wsFind(spaces, wsName);
        if (sp == nullptr) return true;
        if (!sameUser(sp->owner, user)) { cout << "Only the workspace owner can manage members.\n"; return false; }
        if (wsPublic(*sp)) { cout << "'" << sp->name << "' is a public workspace. Everyone is already a member.\n"; return false; }

        commsBanner("MEMBERS OF " + sp->name);
        for (size_t i = 0; i < sp->members.size(); ++i)
            cout << "  [" << (i + 1) << "] " << sp->members[i] << (sameUser(sp->members[i], sp->owner) ? "  (owner)" : "") << "\n";
        cout << "\n[1] Add a member\n[2] Remove a member\n[3] Delete this workspace\n[0] Back\n";
        int c = 0;
        if (!readIntIn("Choice: ", 0, 3, c)) continue;
        if (c == 0) return false;

        if (c == 1) {
            string name = trimText(readLn("Username to add: "));
            string real = findAccount(name);
            if (real.empty()) { cout << "No account named '" << name << "' exists.\n"; continue; }
            name = real;
            if (commsHas(sp->members, name)) { cout << name << " is already a member.\n"; continue; }
            sp->members.push_back(name);
            wsSaveSpaces(spaces);
            vector<WsItem> items = wsLoadItems();
            wsLog(items, sp->name, user, user + " added " + name + " to the workspace");
            wsSaveItems(items);
            cout << "[ok] " << name << " added.\n";
        } else if (c == 2) {
            int n = 0;
            if (!readIntIn("Member number to remove: ", 1, static_cast<int>(sp->members.size()), n)) continue;
            string name = sp->members[n - 1];
            if (sameUser(name, sp->owner)) { cout << "The owner cannot be removed.\n"; continue; }
            sp->members.erase(sp->members.begin() + (n - 1));
            wsSaveSpaces(spaces);
            vector<WsItem> items = wsLoadItems();
            wsLog(items, sp->name, user, user + " removed " + name + " from the workspace");
            wsSaveItems(items);
            cout << "[ok] " << name << " removed.\n";
        } else {
            if (!askYN("Delete workspace '" + sp->name + "' and all its tasks and notes")) continue;
            string name = sp->name;
            spaces.erase(remove_if(spaces.begin(), spaces.end(), [&](const WsSpace& s) { return s.name == name; }), spaces.end());
            wsSaveSpaces(spaces);
            vector<WsItem> items = wsLoadItems();
            items.erase(remove_if(items.begin(), items.end(), [&](const WsItem& it) { return it.ws == name; }), items.end());
            wsSaveItems(items);
            cout << "[ok] Workspace deleted.\n";
            return true;
        }
    }
}

// TEAM COLLABORATION: Inside one workspace
void wsOpenWorkspace(const string& wsName, const string& user) {
    while (true) {
        vector<WsSpace> spaces = wsLoadSpaces();
        WsSpace* sp = wsFind(spaces, wsName);
        if (sp == nullptr || !wsMember(*sp, user)) { cout << "That workspace is no longer available to you.\n"; return; }
        WsSpace current = *sp;
        wsPrintBoard(current, wsLoadItems());

        cout << "\n[1] Refresh board\n[2] Post an update\n[3] Add a task\n[4] Update task status\n"
             << "[5] Delete a task/note\n";
        if (sameUser(current.owner, user) && !wsPublic(current)) cout << "[6] Manage members / delete workspace\n";
        cout << "[0] Back\n";
        int c = 0;
        if (!readIntIn("Choice: ", 0, 6, c)) continue;
        switch (c) {
            case 1: break;
            case 2: wsPostNote(current, user); break;
            case 3: wsAddTask(current, user); break;
            case 4: wsUpdateStatus(current, user); break;
            case 5: wsDeleteItem(current, user); break;
            case 6:
                if (sameUser(current.owner, user) && !wsPublic(current)) {
                    if (wsManageMembers(current.name, user)) return;
                }
                break;
            default: return;
        }
    }
}

// TEAM COLLABORATION: Creates a new workspace
void wsCreate(const string& user) {
    string name = trimText(readLn("New workspace name (letters, numbers, _ or -): "));
    if (!commsValidName(name)) { cout << "Invalid name. Use up to 20 letters, numbers, '_' or '-'.\n"; return; }
    vector<WsSpace> spaces = wsLoadSpaces();
    if (wsFind(spaces, name) != nullptr) { cout << "A workspace with that name already exists.\n"; return; }

    WsSpace sp;
    sp.name = name;
    sp.owner = user;
    sp.members.push_back(user);
    string list = readLn("Add members (usernames separated by commas, blank = none yet): ");
    for (const string& m : commsSplitList(list)) {
        string real = findAccount(m);
        if (real.empty()) { cout << "Skipped '" << m << "': no such account.\n"; continue; }
        if (!commsHas(sp.members, real)) sp.members.push_back(real);
    }
    spaces.push_back(sp);
    wsSaveSpaces(spaces);
    vector<WsItem> items = wsLoadItems();
    wsLog(items, name, user, user + " created the workspace");
    wsSaveItems(items);
    cout << "[TEAM COLLABORATION] Workspace '" << name << "' created with " << sp.members.size() << " member(s).\n";
}

// TEAM COLLABORATION: All open tasks assigned to the user
void wsMyTasks(const string& user) {
    vector<WsSpace> spaces = wsLoadSpaces();
    vector<WsItem> items = wsLoadItems();
    commsBanner("MY TASKS");
    int n = 0;
    for (const auto& it : items) {
        if (it.kind != "TASK" || it.status == "DONE" || !sameUser(it.assignee, user)) continue;
        bool member = false;
        for (const auto& s : spaces) if (s.name == it.ws && wsMember(s, user)) member = true;
        if (!member) continue;
        cout << "  [" << it.ws << "] #" << it.id << " [" << it.priority << "] " << it.text
             << " | " << wsStatusLabel(it.status) << " | due: " << it.due << "\n";
        ++n;
    }
    if (n == 0) cout << "  Nothing assigned to you. Nice!\n";
}

// TEAM COLLABORATION: Workspace list and actions
void wsMenu(const string& user) {
    while (true) {
        vector<WsSpace> spaces = wsLoadSpaces();
        vector<WsItem> items = wsLoadItems();
        vector<const WsSpace*> mine;
        for (const auto& s : spaces) if (wsMember(s, user)) mine.push_back(&s);

        commsBanner("TEAM WORKSPACES");
        for (size_t i = 0; i < mine.size(); ++i) {
            const WsSpace& s = *mine[i];
            cout << "  [" << (i + 1) << "] " << s.name << "  -  "
                 << (wsPublic(s) ? string("public") : to_string(s.members.size()) + " member(s)")
                 << ", " << wsOpenTaskCount(items, s.name) << " open task(s), owner: " << s.owner << "\n";
        }
        cout << "\n[1] Open a workspace\n[2] Create a workspace\n[3] My tasks\n[4] Leave a workspace\n[0] Back\n";
        int c = 0;
        if (!readIntIn("Choice: ", 0, 4, c)) continue;
        if (c == 0) return;

        if (c == 1) {
            if (mine.empty()) { cout << "You are not in any workspace yet.\n"; continue; }
            int n = 0;
            if (!readIntIn("Workspace number: ", 1, static_cast<int>(mine.size()), n)) continue;
            wsOpenWorkspace(mine[n - 1]->name, user);
        } else if (c == 2) {
            wsCreate(user);
        } else if (c == 3) {
            wsMyTasks(user);
        } else {
            if (mine.empty()) continue;
            int n = 0;
            if (!readIntIn("Workspace number to leave: ", 1, static_cast<int>(mine.size()), n)) continue;
            string name = mine[n - 1]->name;
            WsSpace* sp = wsFind(spaces, name);
            if (sp == nullptr) continue;
            if (wsPublic(*sp)) { cout << "Public workspaces cannot be left.\n"; continue; }
            if (sameUser(sp->owner, user)) { cout << "You own this workspace. Delete it from 'Manage members' instead.\n"; continue; }
            if (!askYN("Leave '" + name + "'")) continue;
            commsRemove(sp->members, user);
            wsSaveSpaces(spaces);
            vector<WsItem> all = wsLoadItems();
            wsLog(all, name, user, user + " left the workspace");
            wsSaveItems(all);
            cout << "[ok] You left '" << name << "'.\n";
        }
    }
}

// ============================================================================
//  MESSAGING PLATFORM: data
// ============================================================================
struct ChatMsg {
    int id = 0;
    string stamp, type, sender, target, text;   // type: "D" direct, "G" group
};

struct ChatGroup {
    string name, creator;
    vector<string> members;
};

struct ReadMark {
    string user, conv;
    int last = 0;
};

vector<ChatMsg> chatLoadMsgs() {
    vector<ChatMsg> out;
    ifstream in(CHAT_MSG_FILE);
    string line;
    while (getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        vector<string> f = splitBar(line);
        if (f.size() < 6) continue;
        ChatMsg m;
        m.id = atoi(f[0].c_str()); m.stamp = f[1]; m.type = f[2]; m.sender = f[3]; m.target = f[4]; m.text = f[5];
        out.push_back(m);
    }
    return out;
}

void chatSaveMsgs(const vector<ChatMsg>& list) {
    fs::create_directories("data");
    ofstream out(CHAT_MSG_FILE);
    for (const auto& m : list)
        out << m.id << "|" << m.stamp << "|" << m.type << "|" << m.sender << "|" << m.target << "|" << m.text << "\n";
}

vector<ChatGroup> chatLoadGroups() {
    vector<ChatGroup> out;
    ifstream in(CHAT_GROUP_FILE);
    string line;
    while (getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        vector<string> f = splitBar(line);
        if (f.size() < 3) continue;
        ChatGroup g;
        g.name = f[0]; g.creator = f[1]; g.members = commsSplitList(f[2]);
        out.push_back(g);
    }
    return out;
}

void chatSaveGroups(const vector<ChatGroup>& list) {
    fs::create_directories("data");
    ofstream out(CHAT_GROUP_FILE);
    for (const auto& g : list) out << g.name << "|" << g.creator << "|" << commsJoinList(g.members, ",") << "\n";
}

vector<ReadMark> chatLoadReads() {
    vector<ReadMark> out;
    ifstream in(CHAT_READ_FILE);
    string line;
    while (getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        vector<string> f = splitBar(line);
        if (f.size() < 3) continue;
        ReadMark r;
        r.user = f[0]; r.conv = f[1]; r.last = atoi(f[2].c_str());
        out.push_back(r);
    }
    return out;
}

void chatSaveReads(const vector<ReadMark>& list) {
    fs::create_directories("data");
    ofstream out(CHAT_READ_FILE);
    for (const auto& r : list) out << r.user << "|" << r.conv << "|" << r.last << "\n";
}

int chatLastRead(const vector<ReadMark>& reads, const string& user, const string& conv) {
    for (const auto& r : reads) if (sameUser(r.user, user) && r.conv == conv) return r.last;
    return 0;
}

void chatMarkRead(const string& user, const string& conv, int lastId) {
    vector<ReadMark> reads = chatLoadReads();
    for (auto& r : reads) {
        if (sameUser(r.user, user) && r.conv == conv) {
            if (lastId > r.last) { r.last = lastId; chatSaveReads(reads); }
            return;
        }
    }
    ReadMark r;
    r.user = user; r.conv = conv; r.last = lastId;
    reads.push_back(r);
    chatSaveReads(reads);
}

ChatGroup* chatFindGroup(vector<ChatGroup>& groups, const string& name) {
    for (auto& g : groups) if (sameUser(g.name, name)) return &g;
    return nullptr;
}

int chatNextId() {
    int m = 0;
    for (const auto& x : chatLoadMsgs()) if (x.id > m) m = x.id;
    return m + 1;
}

// MESSAGING PLATFORM: Sends a direct (D) or group (G) message
void chatSend(const string& sender, const string& type, const string& target, const string& text) {
    fs::create_directories("data");
    ofstream out(CHAT_MSG_FILE, ios::app);
    out << chatNextId() << "|" << commsStamp() << "|" << type << "|" << sender << "|" << target << "|" << text << "\n";
}

// One conversation in the chat list (a person or a group)
struct ChatConv {
    string key, label, type, target;
    int unread = 0;
    int lastId = 0;
    string preview, stamp;
};

// MESSAGING PLATFORM: Builds the list of chats the user can see, newest first
vector<ChatConv> chatConversations(const string& user) {
    vector<ChatMsg> msgs = chatLoadMsgs();
    vector<ChatGroup> groups = chatLoadGroups();
    vector<ReadMark> reads = chatLoadReads();
    vector<ChatConv> out;

    auto getConv = [&](const string& key, const string& label, const string& type, const string& target) -> ChatConv& {
        for (auto& c : out) if (c.key == key) return c;
        ChatConv c;
        c.key = key; c.label = label; c.type = type; c.target = target;
        out.push_back(c);
        return out.back();
    };

    for (const auto& m : msgs) {
        ChatConv* conv = nullptr;
        if (m.type == "D") {
            if (!sameUser(m.sender, user) && !sameUser(m.target, user)) continue;
            string other = sameUser(m.sender, user) ? m.target : m.sender;
            conv = &getConv("D:" + lowerText(other), "@" + other, "D", other);
        } else {
            ChatGroup* g = chatFindGroup(groups, m.target);
            if (g == nullptr || !commsHas(g->members, user)) continue;
            conv = &getConv("G:" + lowerText(g->name), "#" + g->name, "G", g->name);
        }
        conv->lastId = m.id;
        conv->stamp = m.stamp;
        conv->preview = fitText((sameUser(m.sender, user) ? string("You") : m.sender) + ": " + m.text, 40);
        if (m.id > chatLastRead(reads, user, conv->key) && !sameUser(m.sender, user)) ++conv->unread;
    }
    for (const auto& g : groups) {
        if (commsHas(g.members, user)) getConv("G:" + lowerText(g.name), "#" + g.name, "G", g.name);
    }
    sort(out.begin(), out.end(), [](const ChatConv& a, const ChatConv& b) { return a.lastId > b.lastId; });
    return out;
}

int chatUnreadTotal(const string& user) {
    int n = 0;
    for (const auto& c : chatConversations(user)) n += c.unread;
    return n;
}

bool chatInConv(const ChatMsg& m, const string& user, const ChatConv& conv) {
    if (conv.type == "D") {
        return m.type == "D" &&
               ((sameUser(m.sender, user) && sameUser(m.target, conv.target)) ||
                (sameUser(m.sender, conv.target) && sameUser(m.target, user)));
    }
    return m.type == "G" && sameUser(m.target, conv.target);
}

// MESSAGING PLATFORM: A chat window - shows the history and lets the user reply
void chatOpen(const string& user, const ChatConv& conv) {
    bool showAll = false;
    while (true) {
        if (conv.type == "G") {
            vector<ChatGroup> groups = chatLoadGroups();
            ChatGroup* g = chatFindGroup(groups, conv.target);
            if (g == nullptr || !commsHas(g->members, user)) {
                cout << "You are no longer a member of this group.\n";
                return;
            }
        }
        vector<ChatMsg> all = chatLoadMsgs();
        vector<const ChatMsg*> thread;
        for (const auto& m : all) if (chatInConv(m, user, conv)) thread.push_back(&m);

        commsBanner("CHAT  " + conv.label);
        if (conv.type == "G") {
            vector<ChatGroup> groups = chatLoadGroups();
            ChatGroup* g = chatFindGroup(groups, conv.target);
            if (g != nullptr) cout << "Members: " << commsJoinList(g->members, ", ") << "\n\n";
        }
        size_t start = (!showAll && thread.size() > 15) ? thread.size() - 15 : 0;
        if (start > 0) cout << "(showing the last 15 of " << thread.size() << " messages; type /all for the full history)\n";
        if (thread.empty()) cout << "No messages yet. Say hello!\n";
        for (size_t i = start; i < thread.size(); ++i) {
            const ChatMsg& m = *thread[i];
            cout << "[" << m.stamp << "] " << (sameUser(m.sender, user) ? string("You") : m.sender) << ": " << m.text << "\n";
        }
        if (!thread.empty()) chatMarkRead(user, conv.key, thread.back()->id);

        string text = trimText(readLn("\nMessage (blank = back, /all = full history): "));
        if (text.empty()) return;
        if (text == "/all") { showAll = true; continue; }
        text = cleanField(text);
        if (text.size() > 300) { text = text.substr(0, 300); cout << "(message shortened to 300 characters)\n"; }
        chatSend(user, conv.type, conv.target, text);
    }
}

// MESSAGING PLATFORM: Starts a direct message to another user
void chatNewDirect(const string& user) {
    string to = trimText(readLn("Send to (username): "));
    string real = findAccount(to);
    if (real.empty()) { cout << "[MESSAGING] No account named '" << to << "' exists. Message not sent.\n"; return; }
    to = real;
    if (sameUser(to, user)) { cout << "[MESSAGING] You cannot message yourself.\n"; return; }
    string text = cleanField(readLn("Message: "));
    if (text.empty()) { cout << "[MESSAGING] Message cannot be empty.\n"; return; }
    if (text.size() > 300) text = text.substr(0, 300);
    chatSend(user, "D", to, text);
    cout << "[MESSAGING] Message sent to '" << to << "'. It is private between you two.\n";
}

// MESSAGING PLATFORM: Creates a group chat with a member list
void chatCreateGroup(const string& user) {
    string name = trimText(readLn("Group name (letters, numbers, _ or -): "));
    if (!commsValidName(name)) { cout << "Invalid name. Use up to 20 letters, numbers, '_' or '-'.\n"; return; }
    vector<ChatGroup> groups = chatLoadGroups();
    if (chatFindGroup(groups, name) != nullptr) { cout << "A group with that name already exists.\n"; return; }

    ChatGroup g;
    g.name = name;
    g.creator = user;
    g.members.push_back(user);
    string list = readLn("Members (usernames separated by commas): ");
    for (const string& m : commsSplitList(list)) {
        string real = findAccount(m);
        if (real.empty()) { cout << "Skipped '" << m << "': no such account.\n"; continue; }
        if (!commsHas(g.members, real)) g.members.push_back(real);
    }
    groups.push_back(g);
    chatSaveGroups(groups);
    cout << "[MESSAGING] Group '#" << name << "' created with " << g.members.size() << " member(s).\n";
}

// MESSAGING PLATFORM: Add/remove members, leave or delete a group
void chatManageGroups(const string& user) {
    while (true) {
        vector<ChatGroup> groups = chatLoadGroups();
        vector<size_t> mine;
        for (size_t i = 0; i < groups.size(); ++i) if (commsHas(groups[i].members, user)) mine.push_back(i);
        commsBanner("MY GROUP CHATS");
        if (mine.empty()) { cout << "You are not in any group chat.\n"; return; }
        for (size_t k = 0; k < mine.size(); ++k) {
            const ChatGroup& g = groups[mine[k]];
            cout << "  [" << (k + 1) << "] #" << g.name << "  (" << g.members.size() << " members, created by " << g.creator << ")\n";
        }
        int n = 0;
        if (!readIntIn("\nGroup number (0 = back): ", 0, static_cast<int>(mine.size()), n) || n == 0) {
            if (n == 0) return;
            continue;
        }
        ChatGroup& g = groups[mine[n - 1]];
        bool isCreator = sameUser(g.creator, user);

        cout << "\n#" << g.name << " members: " << commsJoinList(g.members, ", ") << "\n";
        if (isCreator) cout << "[1] Add a member\n[2] Remove a member\n[3] Delete group\n[0] Back\n";
        else           cout << "[1] Leave group\n[0] Back\n";
        int c = 0;
        if (!readIntIn("Choice: ", 0, isCreator ? 3 : 1, c) || c == 0) continue;

        if (isCreator && c == 1) {
            string m = trimText(readLn("Username to add: "));
            string real = findAccount(m);
            if (real.empty()) { cout << "No account named '" << m << "' exists.\n"; continue; }
            m = real;
            if (commsHas(g.members, m)) { cout << m << " is already in the group.\n"; continue; }
            g.members.push_back(m);
            chatSaveGroups(groups);
            cout << "[ok] " << m << " added.\n";
        } else if (isCreator && c == 2) {
            string m = trimText(readLn("Username to remove: "));
            if (sameUser(m, g.creator)) { cout << "The creator cannot be removed.\n"; continue; }
            if (!commsHas(g.members, m)) { cout << m << " is not in the group.\n"; continue; }
            commsRemove(g.members, m);
            chatSaveGroups(groups);
            cout << "[ok] " << m << " removed.\n";
        } else if (isCreator && c == 3) {
            if (!askYN("Delete group '#" + g.name + "' and its messages")) continue;
            string name = g.name;
            groups.erase(groups.begin() + static_cast<long>(mine[n - 1]));
            chatSaveGroups(groups);
            vector<ChatMsg> msgs = chatLoadMsgs();
            msgs.erase(remove_if(msgs.begin(), msgs.end(),
                                 [&](const ChatMsg& m) { return m.type == "G" && sameUser(m.target, name); }), msgs.end());
            chatSaveMsgs(msgs);
            cout << "[ok] Group deleted.\n";
        } else if (!isCreator && c == 1) {
            if (!askYN("Leave '#" + g.name + "'")) continue;
            commsRemove(g.members, user);
            chatSaveGroups(groups);
            cout << "[ok] You left the group.\n";
        }
    }
}

// MESSAGING PLATFORM: Searches the messages the user is allowed to see
void chatSearch(const string& user) {
    string key = lowerText(trimText(readLn("Search for: ")));
    if (key.empty()) return;
    vector<ChatConv> convs = chatConversations(user);
    vector<ChatMsg> msgs = chatLoadMsgs();
    commsBanner("SEARCH RESULTS");
    int shown = 0;
    for (size_t i = msgs.size(); i > 0 && shown < 30; --i) {
        const ChatMsg& m = msgs[i - 1];
        if (lowerText(m.text).find(key) == string::npos) continue;
        for (const auto& c : convs) {
            if (!chatInConv(m, user, c)) continue;
            cout << "  " << c.label << "  [" << m.stamp << "] " << (sameUser(m.sender, user) ? string("You") : m.sender)
                 << ": " << m.text << "\n";
            ++shown;
            break;
        }
    }
    if (shown == 0) cout << "  No messages found.\n";
}

// MESSAGING PLATFORM: Chat list and actions
void chatMenu(const string& user) {
    while (true) {
        vector<ChatConv> convs = chatConversations(user);
        commsBanner("MESSAGING  -  " + user);
        if (convs.empty()) cout << "No chats yet. Send a direct message or create a group.\n";
        for (size_t i = 0; i < convs.size(); ++i) {
            const ChatConv& c = convs[i];
            cout << "  [" << (i + 1) << "] " << c.label;
            if (c.unread > 0) cout << "  (" << c.unread << " new)";
            if (!c.preview.empty()) cout << "   [" << c.stamp << "] " << c.preview;
            cout << "\n";
        }
        cout << "\n[1] Open a chat\n[2] New direct message\n[3] Create a group chat\n"
             << "[4] Manage my group chats\n[5] Search messages\n[0] Back\n";
        int c = 0;
        if (!readIntIn("Choice: ", 0, 5, c)) continue;
        switch (c) {
            case 1: {
                if (convs.empty()) { cout << "You have no chats yet.\n"; break; }
                int n = 0;
                if (!readIntIn("Chat number: ", 1, static_cast<int>(convs.size()), n)) break;
                chatOpen(user, convs[n - 1]);
                break;
            }
            case 2: chatNewDirect(user); break;
            case 3: chatCreateGroup(user); break;
            case 4: chatManageGroups(user); break;
            case 5: chatSearch(user); break;
            default: return;
        }
    }
}

// ============================================================================
//  ONE-TIME SETUP / IMPORT OF THE OLD FILES
// ============================================================================
void commsPrepareData() {
    fs::create_directories("data");

    // Workspaces: always have a public "General" workspace
    if (!fs::exists(WS_SPACES_FILE)) {
        WsSpace general;
        general.name = "General";
        general.owner = "system";
        general.members.push_back("*");
        wsSaveSpaces(vector<WsSpace>(1, general));
    }
    // Import the old single shared board (user|item) into General as notes
    if (!fs::exists(WS_ITEMS_FILE)) {
        vector<WsItem> items;
        ifstream in(LEGACY_WS_FILE);
        string line;
        while (getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;
            vector<string> f = splitBar(line);
            if (f.size() < 2) continue;
            WsItem it;
            it.id = wsNextItemId(items);
            it.ws = "General"; it.stamp = "earlier"; it.author = f[0]; it.kind = "NOTE"; it.text = f[1];
            items.push_back(it);
        }
        wsSaveItems(items);
    }

    // Import old direct/group messages (type|sender|target|message)
    if (!fs::exists(CHAT_MSG_FILE)) {
        vector<ChatMsg> msgs;
        vector<ChatGroup> groups = chatLoadGroups();
        ifstream in(LEGACY_MSG_FILE);
        string line;
        while (getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;
            vector<string> f = splitBar(line);
            if (f.size() < 4) continue;
            ChatMsg m;
            m.id = static_cast<int>(msgs.size()) + 1;
            m.stamp = "earlier";
            m.type = (lowerText(f[0]).rfind("g", 0) == 0) ? "G" : "D";
            m.sender = f[1]; m.target = f[2]; m.text = f[3];
            if (m.type == "G") {
                ChatGroup* g = chatFindGroup(groups, m.target);
                if (g == nullptr) {
                    ChatGroup ng;
                    ng.name = m.target; ng.creator = m.sender;
                    groups.push_back(ng);
                    g = &groups.back();
                }
                if (!commsHas(g->members, m.sender)) g->members.push_back(m.sender);
            }
            msgs.push_back(m);
        }
        chatSaveMsgs(msgs);
        chatSaveGroups(groups);
    }
    if (!fs::exists(CHAT_GROUP_FILE)) chatSaveGroups(vector<ChatGroup>());
    if (!fs::exists(CHAT_READ_FILE)) chatSaveReads(vector<ReadMark>());
}

} // namespace

// TEAM COLLABORATION & MESSAGING: Main menu (workspaces + private/group messaging)
void runWorkspaceAndMessagesModule(const string& username) {
    commsPrepareData();
    int choice = -1;
    while (choice != 0) {
        int unread = chatUnreadTotal(username);
        int tasks = wsTasksFor(username);
        commsBanner("TEAM COLLABORATION & MESSAGING");
        cout << "Signed in as: " << username << "\n";
        if (unread > 0) cout << "You have " << unread << " unread message(s).\n";
        if (tasks > 0)  cout << "You have " << tasks << " open task(s) assigned to you.\n";
        cout << "\n[1] Team Workspaces (shared boards, tasks, updates)\n";
        cout << "[2] Messages (direct & group chats)" << (unread > 0 ? "  (" + to_string(unread) + " new)" : string("")) << "\n";
        cout << "[0] Back to Dashboard\n";
        if (!readIntIn("Choice: ", 0, 2, choice)) { choice = -1; continue; }

        switch (choice) {
            case 1: wsMenu(username); break;
            case 2: chatMenu(username); break;
            default: break;
        }
    }
}

// ONLINE TUTOR: Role-aware entry point. Student, Engineer, Tutor and Admin each get their own menu.
void runOnlineTutorModule(Session& activeSession) {
    string roleText;
    bool foundRole = readRole(activeSession, roleText, Prio<3>{});
    UserKind role = foundRole ? parseRole(roleText) : UserKind::Unknown;

    if (!foundRole) {
        cout << "[ONLINE TUTOR] Could not read the role from Session (no 'role' member found). Showing the Student view.\n";
    } else if (role == UserKind::Unknown) {
        cout << "[ONLINE TUTOR] Unrecognized role '" << roleText << "'. Showing the Student view.\n";
    }

    TutorStore st = loadAll();
    switch (role) {
        case UserKind::Tutor:    tutorTutorHub(activeSession, st);    break;
        case UserKind::Engineer: engineerTutorHub(activeSession, st); break;
        case UserKind::Admin:    adminTutorHub(activeSession, st);    break;
        case UserKind::Student:
        case UserKind::Unknown:
        default:                 studentTutorHub(activeSession, st);  break;
    }
}