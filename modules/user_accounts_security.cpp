#include "user_accounts_security.hpp"    // Declares Session and auth functions
#include "input_utils.hpp" // Shared safe input helpers (used by the admin panel)
#include <algorithm> // Provides transform, find, remove
#include <cctype>    // Provides tolower
#include <cmath>     // Provides isfinite, floor, fabs
#include <cstdlib>   // Provides strtod
#include <ctime>     // Provides time, strftime
#include <filesystem>// Provides filesystem directory/file checks
#include <fstream>   // Provides ifstream and ofstream for file persistence
#include <iomanip>   // Provides fixed, setprecision, setw, and left formatting
#include <iostream>  // Provides cin and cout for console I/O
#include <limits>    // Provides numeric_limits for input clearing
#include <random>    // Provides random_device, mt19937, and uniform_int_distribution
#include <sstream>   // Provides stringstream for pipe-delimited parsing
#include <string>    // Provides string
#include <vector>    // Provides vector for updating records

using namespace std; // Brings std names into auth.cpp
namespace fs = filesystem; // Short alias for std::filesystem

namespace { // Private helpers internal to auth.cpp

// AUTH & SECURITY: Secret code required to sign up as Admin (change it to your own)
const string ADMIN_INVITE_CODE = "ENGENIUS-ADMIN";

// AUTH & SECURITY: Simple reversible cipher to encode/decode passwords in local storage
string transformCipher(const string& input, bool encrypt) {
    string out = input; // Copy input string so original stays intact
    int direction = encrypt ? 1 : -1; // +1 to encode, -1 to decode
    for (size_t i = 0; i < out.size(); ++i) {
        int shift = (3 + static_cast<int>(i % 5)) * direction; // Position-based shift
        unsigned char u = static_cast<unsigned char>(out[i]);
        out[i] = static_cast<char>(static_cast<unsigned int>(u + shift) & 0xFFu);
    }
    return out;
}

// AUTH & SECURITY: Checks whether a username already exists in data/users.txt
bool userExists(const string& targetUser) {
    ifstream in("data/users.txt"); // Open users database
    string line;
    while (getline(in, line)) {
        if (line.empty()) continue;
        stringstream ss(line);
        string user;
        if (getline(ss, user, '|') && user == targetUser) {
            return true; // Duplicate username found
        }
    }
    return false;
}

// AUTH & SECURITY: Prompts user to choose a role-based permission tier
string chooseRole() {
    int choice = 0; // Menu choice for role
    while (true) {
        cout << "\nSelect Role:\n";
        cout << "[1] Student\n";
        cout << "[2] Tutor\n";
        cout << "[3] Admin\n";
        cout << "[4] Engineer\n";
        cout << "Choice: ";
        if (cin >> choice) {
            cin.ignore(numeric_limits<streamsize>::max(), '\n');
            switch (choice) {
                case 1: return "Student";
                case 2: return "Tutor";
                case 3: {
                    string code;
                    cout << "Enter admin invite code: ";
                    getline(cin, code);
                    if (code == ADMIN_INVITE_CODE) return "Admin";
                    cout << "Wrong code. Admin role not granted. Pick another role.\n";
                    break;
                }
                case 4: return "Engineer";
                default: cout << "Invalid choice. Try again.\n";
            }
        } else {
            cin.clear();
            cin.ignore(numeric_limits<streamsize>::max(), '\n');
            cout << "Please enter a valid number.\n";
        }
    }
}

// AUTH & SECURITY: Generates a 6-digit MFA code and saves it to data/mfa_inbox.txt
int generateAndSaveMfa(const string& username) {
    static random_device rd;
    static mt19937 gen(rd());
    uniform_int_distribution<int> dist(100000, 999999);
    int code = dist(gen); // Fresh 6-digit code (100000..999999)

    fs::create_directories("data");
    ofstream out("data/mfa_inbox.txt", ios::app); // Append MFA message
    if (out.is_open()) {
        out << "User: " << username << " | MFA Code: " << code << "\n";
    }
    return code;
}

} // namespace

// AUTH & SECURITY: Creates data folders and seeds default accounts if missing
void initAuthFiles() {
    fs::create_directories("data");         // Create main data folder
    fs::create_directories("data/backups"); // Create backup folder for cloud vault

    if (!fs::exists("data/mfa_inbox.txt")) { // Create MFA inbox file
        ofstream mfa("data/mfa_inbox.txt");
    }
}

// AUTH & SECURITY: Creates a new user account with encoded password, role, and profile
bool registerUser() {
    string username, password, bio;
    cout << "\n--- Sign Up ---\n";
    cout << "Enter username: ";
    getline(cin >> ws, username);

    if (username.empty() || username.find('|') != string::npos) {
        cout << "Invalid username (cannot be empty or contain '|').\n";
        return false;
    }
    if (userExists(username)) {
        cout << "That username is already taken.\n";
        return false;
    }

    cout << "Create password: ";
    getline(cin, password);
    if (password.empty() || password.find('|') != string::npos) {
        cout << "Invalid password.\n";
        return false;
    }

    string role = chooseRole(); // Assign user role
    cout << "Short profile bio/title: ";
    getline(cin, bio);
    if (bio.empty()) bio = role + " member";
    for (char& ch : bio) {
        if (ch == '|') ch = '/'; // Avoid breaking pipe-delimited record format
    }

    double startingBalance = 0.00; // Every role starts with an empty wallet

    fs::create_directories("data");
    ofstream out("data/users.txt", ios::app);
    if (!out.is_open()) {
        cout << "Error saving user account.\n";
        return false;
    }

    out << username << "|" << transformCipher(password, true) << "|"
        << role << "|" << fixed << setprecision(2) << startingBalance
        << "|" << bio << "|0\n";

    cout << "Account created for '" << username << "' as [" << role << "]!\n";
    return true;
}

// AUTH & SECURITY: Logs in user with encoded password check + 6-digit MFA verification
bool loginUser(Session& activeSession) {
    string username, password;
    cout << "\n--- Login ---\n";
    cout << "Username: ";
    getline(cin >> ws, username);
    cout << "Password: ";
    getline(cin, password);

    ifstream in("data/users.txt");
    if (!in.is_open()) {
        cout << "Could not open users database.\n";
        return false;
    }

    string expectedEncoded = transformCipher(password, true); // Encode entered password for comparison
    string line;
    bool found = false;
    string role, balanceStr, bio, privStr;

    while (getline(in, line)) {
        if (line.empty()) continue;
        stringstream ss(line);
        string u, p;
        if (getline(ss, u, '|') &&
            getline(ss, p, '|') &&
            getline(ss, role, '|') &&
            getline(ss, balanceStr, '|')) {
            getline(ss, bio, '|');
            getline(ss, privStr, '|');
            if (u == username && p == expectedEncoded) {
                found = true;
                break;
            }
        }
    }

    if (!found) {
        cout << "Invalid username or password.\n";
        return false;
    }

    // ADMIN PANEL: Accounts suspended by an admin cannot log in
    if (isAccountSuspended(username)) {
        cout << "This account is suspended. Please contact an administrator.\n";
        return false;
    }

    int mfaCode = generateAndSaveMfa(username); // Generate and log MFA code
    cout << "\n[MFA] Verification code written to 'data/mfa_inbox.txt'.\n";

    int enteredCode = 0;
    cout << "Enter 6-digit MFA code: ";
    if (!(cin >> enteredCode)) {
        cin.clear();
        cin.ignore(numeric_limits<streamsize>::max(), '\n');
        cout << "Invalid MFA input. Login cancelled.\n";
        return false;
    }
    cin.ignore(numeric_limits<streamsize>::max(), '\n');

    if (enteredCode != mfaCode) {
        cout << "MFA verification failed.\n";
        return false;
    }

    activeSession.loggedIn = true;
    activeSession.username = username;
    activeSession.role = role;
    activeSession.profileBio = bio.empty() ? (role + " user") : bio;
    activeSession.privateProfile = (privStr == "1");
    try {
        activeSession.walletBalance = stod(balanceStr);
    } catch (...) {
        activeSession.walletBalance = 0.0;
    }

    cout << "\nWelcome, " << activeSession.username << " (" << activeSession.role << ")!\n";
    return true;
}

// AUTH & PROFILES: Displays and updates profile bio, privacy setting, and encryption status
void manageProfileAndPrivacy(Session& activeSession) {
    int choice = -1;
    while (choice != 0) {
        cout << "\n--- USER PROFILE, PRIVACY & ENCRYPTION ---\n";
        cout << left << setw(22) << "Username:" << activeSession.username << "\n";
        cout << left << setw(22) << "Role:" << activeSession.role << "\n";
        cout << left << setw(22) << "Profile Bio:"
             << (activeSession.privateProfile ? "[Hidden - Private Mode]" : activeSession.profileBio) << "\n";
        cout << left << setw(22) << "Privacy Mode:"
             << (activeSession.privateProfile ? "Private (ON)" : "Standard (OFF)") << "\n";
        cout << left << setw(22) << "Credential Cipher:" << "Active (Local Shift Encoding)\n";
        cout << left << setw(22) << "Wallet Balance:" << "PHP " << fixed << setprecision(2)
             << activeSession.walletBalance << "\n";
        cout << "\n[1] Update Profile Bio\n";
        cout << "[2] Toggle Privacy Mode\n";
        cout << "[3] Top Up Wallet\n"; // Custom amount now entered after choosing this option
        cout << "[0] Back to Dashboard\n";
        cout << "Choice: ";

        if (!(cin >> choice)) {
            cin.clear();
            cin.ignore(numeric_limits<streamsize>::max(), '\n');
            choice = -1;
            continue;
        }
        cin.ignore(numeric_limits<streamsize>::max(), '\n');

        if (choice == 1) {
            string newBio;
            cout << "New profile bio: ";
            getline(cin, newBio);
            if (!newBio.empty()) {
                for (char& ch : newBio) if (ch == '|') ch = '/';
                activeSession.profileBio = newBio;
                saveSessionProfile(activeSession);
                cout << "Profile bio updated.\n";
            }
        } else if (choice == 2) {
            activeSession.privateProfile = !activeSession.privateProfile;
            saveSessionProfile(activeSession);
            cout << "Privacy mode is now " << (activeSession.privateProfile ? "ON" : "OFF") << ".\n";
        } else if (choice == 3) {
            double amount = 0.0; // Custom top-up amount entered by the user
            cout << "Enter top-up amount (PHP): ";
            if (!(cin >> amount)) {
                cin.clear(); // Reset the error state after non-numeric input
                cin.ignore(numeric_limits<streamsize>::max(), '\n');
                cout << "Invalid amount. Please enter a number.\n";
            } else {
                cin.ignore(numeric_limits<streamsize>::max(), '\n');
                if (amount <= 0.0) {
                    cout << "Amount must be greater than 0.\n";
                } else if (amount > 50000.00) { // Cap per top-up (change or remove as needed)
                    cout << "Maximum top-up per transaction is PHP 50,000.00.\n";
                } else {
                    amount = static_cast<long long>(amount * 100 + 0.5) / 100.0; // Round to centavos
                    if (amount <= 0.0) {
                        cout << "Amount is too small (minimum PHP 0.01).\n";
                    } else {
                        activeSession.walletBalance += amount;
                        updateWalletBalance(activeSession.username, activeSession.walletBalance);
                        cout << "Added PHP " << fixed << setprecision(2) << amount << " to wallet.\n";
                    }
                }
            }
        }
    }
}

// AUTH & PROFILES: Rewrites data/users.txt with updated wallet balance and session profile flags
bool updateWalletBalance(const string& username, double newBalance) {
    ifstream in("data/users.txt");
    if (!in.is_open()) return false;

    vector<string> lines;
    string line;
    while (getline(in, line)) {
        if (line.empty()) continue;
        stringstream ss(line);
        string u, p, role, bal, bio, priv;
        getline(ss, u, '|');
        getline(ss, p, '|');
        getline(ss, role, '|');
        getline(ss, bal, '|');
        getline(ss, bio, '|');
        getline(ss, priv, '|');

        if (u == username) {
            ostringstream updated;
            updated << u << "|" << p << "|" << role << "|"
                    << fixed << setprecision(2) << newBalance << "|"
                    << (bio.empty() ? "Member" : bio) << "|"
                    << (priv.empty() ? "0" : priv);
            lines.push_back(updated.str());
        } else {
            lines.push_back(line);
        }
    }
    in.close();

    fs::create_directories("data");
    ofstream out("data/users.txt");
    for (const string& l : lines) {
        out << l << "\n";
    }
    return true;
}

bool saveSessionProfile(const Session& s) {
    ifstream in("data/users.txt");
    if (!in.is_open()) return false;

    vector<string> lines;
    string line;
    while (getline(in, line)) {
        if (line.empty()) continue;
        stringstream ss(line);
        string u, p, role, bal, bio, priv;
        getline(ss, u, '|');
        getline(ss, p, '|');
        getline(ss, role, '|');
        getline(ss, bal, '|');
        getline(ss, bio, '|');
        getline(ss, priv, '|');

        if (u == s.username) {
            ostringstream updated;
            updated << u << "|" << p << "|" << role << "|"
                    << fixed << setprecision(2) << s.walletBalance << "|"
                    << (s.profileBio.empty() ? "Member" : s.profileBio) << "|"
                    << (s.privateProfile ? "1" : "0");
            lines.push_back(updated.str());
        } else {
            lines.push_back(line);
        }
    }
    in.close();

    ofstream out("data/users.txt");
    for (const string& l : lines) out << l << "\n";
    return true;
}

// AUTH & SECURITY: Lists registered accounts and roles for Admin inspection
void viewAllUsersAdmin() {
    ifstream in("data/users.txt");
    cout << "\n--- ADMIN: REGISTERED ACCOUNTS ---\n";
    cout << left << setw(22) << "Username" << setw(8) << "Role"
         << right << setw(8) << "Wallet" << "  " << left << "Profile\n";
    cout << string(50, '-') << "\n";

    string line;
    while (getline(in, line)) {
        if (line.empty()) continue;
        stringstream ss(line);
        string u, p, role, bal, bio, priv;
        getline(ss, u, '|');
        getline(ss, p, '|');
        getline(ss, role, '|');
        getline(ss, bal, '|');
        getline(ss, bio, '|');
        getline(ss, priv, '|');

        string shownBio = (priv == "1") ? "[Private]" : bio;
        cout << left << setw(22) << u << setw(8) << role
             << right << setw(8) << bal << "  " << left << shownBio << "\n";
    }
}

// ============================================================================
//  ADMIN PANEL & PLATFORM COMMISSION
//  Data files (all in data/):
//    suspended.txt      one suspended username per line
//    admin_audit.log    every admin action (who, what, to whom)
//    announcements.txt  time|admin|text
//    settings.txt       commission=12.5   (percent of every tutor booking)
// ============================================================================
namespace { // Private admin helpers (second anonymous namespace in this file)

const char* USERS_FILE      = "data/users.txt";
const char* SUSPENDED_FILE  = "data/suspended.txt";
const char* AUDIT_FILE      = "data/admin_audit.log";
const char* ANNOUNCE_FILE   = "data/announcements.txt";
const char* SETTINGS_FILE   = "data/settings.txt";
const char* BOOKINGS_FILE   = "data/tutor_bookings.txt";
const char* TUTORS_FILE     = "data/tutors.txt";

constexpr double DEFAULT_COMMISSION = 0.10; // 10% unless the admin changes it
constexpr double MAX_COMMISSION_PCT = 50.0; // Safety cap so a typo cannot take everything
const vector<string> ROLES = {"Student", "Tutor", "Engineer", "Admin"};

typedef vector<string> Row; // users.txt record: 0 user, 1 password, 2 role, 3 wallet, 4 bio, 5 private flag, ...

// ------------------------------------------------------------ small helpers
string stamp() {
    time_t now = time(nullptr);
    tm b{};
#if defined(_WIN32)
    localtime_s(&b, &now);
#else
    localtime_r(&now, &b);
#endif
    char buf[32];
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", &b);
    return string(buf);
}

string lower(string s) {
    transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); });
    return s;
}

vector<string> split(const string& s, char sep = '|') {
    vector<string> f;
    string cur;
    for (char c : s) {
        if (c == sep) { f.push_back(cur); cur.clear(); }
        else cur.push_back(c);
    }
    f.push_back(cur);
    return f;
}

// Makes text safe for '|' separated files
string clean(string s) {
    for (char& c : s) if (c == '|' || c == '\n' || c == '\r') c = '/';
    return s;
}

string fit(const string& s, size_t w) { return s.size() <= w ? s : s.substr(0, w - 2) + ".."; }

string money(double v) {
    ostringstream o;
    o << "PHP " << fixed << setprecision(2) << v;
    return o.str();
}

// Restores cout formatting when a function ends
struct FmtGuard {
    ios_base::fmtflags f; streamsize p;
    FmtGuard() : f(cout.flags()), p(cout.precision()) {}
    ~FmtGuard() { cout.flags(f); cout.precision(p); }
};

vector<string> readLines(const char* path) {
    vector<string> out;
    ifstream in(path);
    string line;
    while (getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.find_first_not_of(" \t") != string::npos) out.push_back(line);
    }
    return out;
}

bool writeLinesAtomic(const char* path, const vector<string>& lines) {
    fs::create_directories("data");
    const string tmp = string(path) + ".tmp";
    {
        ofstream out(tmp, ios::trunc);
        if (!out) return false;
        for (const string& l : lines) out << l << "\n";
        out.flush();
        if (!out) return false;
    }
    error_code ec;
    fs::rename(tmp, path, ec); // temp file first, so a crash never leaves a half-written file
    return !ec;
}

// ------------------------------------------------------------ users.txt access
vector<Row> loadUsers() {
    vector<Row> rows;
    for (const string& line : readLines(USERS_FILE)) {
        Row r = split(line);
        while (r.size() < 6) r.push_back(r.size() == 5 ? "0" : "");
        rows.push_back(r);
    }
    return rows;
}

bool saveUsers(const vector<Row>& rows) {
    vector<string> lines;
    for (const Row& r : rows) {
        string l;
        for (size_t i = 0; i < r.size(); ++i) l += (i ? "|" : "") + r[i];
        lines.push_back(l);
    }
    return writeLinesAtomic(USERS_FILE, lines);
}

// Asks for a username and returns its row index, or -1
int askUser(const vector<Row>& rows) {
    string name = input::readLine("Username (blank = cancel): ");
    if (name.empty()) { cout << "Cancelled.\n"; return -1; }
    for (size_t i = 0; i < rows.size(); ++i) if (rows[i][0] == name) return static_cast<int>(i);
    cout << "No account named '" << name << "'.\n";
    return -1;
}

// ------------------------------------------------------------ audit log
void audit(const string& admin, const string& action, const string& target, const string& detail = "") {
    fs::create_directories("data");
    ofstream log(AUDIT_FILE, ios::app);
    log << stamp() << " | admin=" << clean(admin) << " | action=" << action
        << " | target=" << clean(target) << (detail.empty() ? "" : " | " + clean(detail)) << "\n";
}

// ------------------------------------------------------------ suspension list
vector<string> loadSuspended() { return readLines(SUSPENDED_FILE); }

bool isSuspendedIn(const vector<string>& list, const string& user) {
    return find(list.begin(), list.end(), user) != list.end();
}

// ------------------------------------------------------------ [1] view / search
void viewUsers() {
    FmtGuard guard;
    vector<Row> rows = loadUsers();
    vector<string> sus = loadSuspended();
    string key = lower(input::readLine("Search by name/role/bio (blank = show all): "));

    cout << "\n--- REGISTERED ACCOUNTS ---\n";
    cout << left << setw(20) << "Username" << setw(10) << "Role" << setw(11) << "Status"
         << setw(16) << "Wallet" << "Profile\n" << string(72, '-') << "\n";
    int shown = 0;
    for (const Row& r : rows) {
        if (!key.empty() && lower(r[0] + " " + r[2] + " " + r[4]).find(key) == string::npos) continue;
        double bal = strtod(r[3].c_str(), nullptr);
        cout << setw(20) << fit(r[0], 19) << setw(10) << r[2]
             << setw(11) << (isSuspendedIn(sus, r[0]) ? "SUSPENDED" : "Active")
             << setw(16) << money(bal) << (r[5] == "1" ? "[Private]" : fit(r[4], 30)) << "\n";
        ++shown;
    }
    cout << "\n" << shown << " of " << rows.size() << " account(s) shown.\n";
}

// ------------------------------------------------------------ [2] change role
void changeRole(const Session& admin) {
    vector<Row> rows = loadUsers();
    int i = askUser(rows);
    if (i < 0) return;
    const string target = rows[i][0];
    if (target == admin.username) { cout << "You cannot change your own role (this prevents locking yourself out).\n"; return; }

    cout << target << " is currently: " << rows[i][2] << "\n";
    for (size_t k = 0; k < ROLES.size(); ++k) cout << "  [" << (k + 1) << "] " << ROLES[k] << "\n";
    int pick = input::readMenuChoice("New role number (0 = cancel): ");
    if (pick < 1 || pick > static_cast<int>(ROLES.size())) { cout << "Cancelled.\n"; return; }
    const string newRole = ROLES[static_cast<size_t>(pick - 1)];
    if (newRole == rows[i][2]) { cout << "Already " << newRole << ".\n"; return; }
    if (newRole == "Admin" && !input::confirm("Give " + target + " full ADMIN powers?")) { cout << "Cancelled.\n"; return; }

    const string oldRole = rows[i][2];
    rows[i][2] = newRole;
    if (!saveUsers(rows)) { cout << "Could not save users.txt.\n"; return; }
    audit(admin.username, "CHANGE_ROLE", target, oldRole + " -> " + newRole);
    cout << "[ok] " << target << " is now " << newRole << ".\n";
}

// ------------------------------------------------------------ [3] suspend / reactivate
void toggleSuspend(const Session& admin) {
    vector<Row> rows = loadUsers();
    int i = askUser(rows);
    if (i < 0) return;
    const string target = rows[i][0];
    if (target == admin.username) { cout << "You cannot suspend your own account.\n"; return; }

    vector<string> sus = loadSuspended();
    if (isSuspendedIn(sus, target)) {
        sus.erase(remove(sus.begin(), sus.end(), target), sus.end());
        writeLinesAtomic(SUSPENDED_FILE, sus);
        audit(admin.username, "REACTIVATE", target);
        cout << "[ok] " << target << " is ACTIVE again and can log in.\n";
    } else {
        sus.push_back(target);
        writeLinesAtomic(SUSPENDED_FILE, sus);
        audit(admin.username, "SUSPEND", target);
        cout << "[ok] " << target << " is SUSPENDED. They cannot log in until reactivated.\n";
    }
}

// ------------------------------------------------------------ [4] delete account
void deleteAccount(const Session& admin) {
    vector<Row> rows = loadUsers();
    int i = askUser(rows);
    if (i < 0) return;
    const string target = rows[i][0];
    if (target == admin.username) { cout << "You cannot delete your own account.\n"; return; }
    if (!input::confirm("Permanently delete '" + target + "' (wallet " + money(strtod(rows[i][3].c_str(), nullptr)) + ")?")) {
        cout << "Cancelled.\n"; return;
    }
    rows.erase(rows.begin() + i);
    if (!saveUsers(rows)) { cout << "Could not save users.txt.\n"; return; }
    vector<string> sus = loadSuspended();
    sus.erase(remove(sus.begin(), sus.end(), target), sus.end());
    writeLinesAtomic(SUSPENDED_FILE, sus);
    audit(admin.username, "DELETE_ACCOUNT", target);
    cout << "[ok] Account '" << target << "' deleted.\n";
}

// ------------------------------------------------------------ [5] reset password
void resetPassword(const Session& admin) {
    vector<Row> rows = loadUsers();
    int i = askUser(rows);
    if (i < 0) return;
    string pw = input::readLine("New temporary password (min 4 chars): ");
    if (pw.size() < 4 || pw.find('|') != string::npos) { cout << "Invalid password (too short or contains '|').\n"; return; }

    string encoded = transformCipher(pw, true);
    if (encoded.find_first_of("|\r\n") != string::npos) {
        // The local cipher can turn some letters into the file separator. Never save such a record.
        cout << "That password cannot be stored safely by the current encoding. Please choose another.\n";
        return;
    }
    rows[i][1] = encoded;
    if (!saveUsers(rows)) { cout << "Could not save users.txt.\n"; return; }
    audit(admin.username, "RESET_PASSWORD", rows[i][0]);
    cout << "[ok] Password reset for " << rows[i][0] << ". Tell them to log in with the temporary password.\n";
}

// ------------------------------------------------------------ [6] adjust wallet
void adjustWallet(Session& admin) {
    vector<Row> rows = loadUsers();
    int i = askUser(rows);
    if (i < 0) return;
    double old = strtod(rows[i][3].c_str(), nullptr);
    cout << rows[i][0] << " wallet: " << money(old) << "\n";

    string s = input::readLine("Amount (+ to add, - to deduct): ");
    char* end = nullptr;
    double amt = strtod(s.c_str(), &end);
    if (s.empty() || *end != '\0' || !isfinite(amt) || amt == 0.0 || fabs(amt) > 100000.0) {
        cout << "Invalid amount (must be a non-zero number up to 100000).\n"; return;
    }
    amt = floor(amt * 100.0 + (amt < 0 ? -0.5 : 0.5)) / 100.0; // whole centavos
    if (old + amt < 0.0) { cout << "That would make the balance negative. Cancelled.\n"; return; }
    string reason = clean(input::readLine("Reason (required): "));
    if (reason.empty()) { cout << "A reason is required. Cancelled.\n"; return; }

    double updated = old + amt;
    ostringstream o;
    o << fixed << setprecision(2) << updated;
    rows[i][3] = o.str();
    if (!saveUsers(rows)) { cout << "Could not save users.txt.\n"; return; }
    if (rows[i][0] == admin.username) admin.walletBalance = updated; // keep the live session in sync
    ostringstream d;
    d << fixed << setprecision(2) << (amt >= 0 ? "+" : "") << amt << " | " << reason;
    audit(admin.username, "WALLET_ADJUST", rows[i][0], d.str());
    cout << "[ok] " << rows[i][0] << " wallet is now " << money(updated) << ".\n";
}

// ------------------------------------------------------------ [7] statistics
int countFiles(const fs::path& dir) {
    error_code ec;
    int n = 0;
    for (fs::directory_iterator it(dir, ec), e; !ec && it != e; it.increment(ec)) {
        error_code ec2;
        if (it->is_regular_file(ec2) && it->path().filename() != "version_history.log") ++n;
    }
    return n;
}

void showStatistics() {
    vector<Row> rows = loadUsers();
    int perRole[4] = {0, 0, 0, 0};
    double totalWallet = 0.0;
    for (const Row& r : rows) {
        totalWallet += strtod(r[3].c_str(), nullptr);
        for (size_t k = 0; k < ROLES.size(); ++k) if (r[2] == ROLES[k]) ++perRole[k];
    }

    int bookings = 0;
    double held = 0, ready = 0, paid = 0;
    for (const string& line : readLines(BOOKINGS_FILE)) {
        vector<string> f = split(line);
        if (f.size() < 6) continue;
        ++bookings;
        double amt = (f[4].rfind("PAID:", 0) == 0) ? strtod(f[4].c_str() + 5, nullptr) : strtod(f[4].c_str(), nullptr);
        if (f[5] == "BOOKED") held += amt;
        else if (f[5] == "COMPLETED") ready += amt;
        else if (f[5] == "PAIDOUT") paid += amt;
    }

    int pendingVerif = 0;
    vector<string> tutors = readLines(TUTORS_FILE);
    for (const string& t : tutors) {
        if (t.find("CV Pending") != string::npos) ++pendingVerif;
        if (t.find("BG Pending") != string::npos) ++pendingVerif;
    }

    const double rate = getCommissionRate();
    cout << "\n--- SYSTEM STATISTICS ---\n";
    cout << "Users            : " << rows.size() << "  (Students " << perRole[0] << ", Tutors " << perRole[1]
         << ", Engineers " << perRole[2] << ", Admins " << perRole[3] << ")\n";
    cout << "Suspended        : " << loadSuspended().size() << "\n";
    cout << "Money in wallets : " << money(totalWallet) << "\n";
    cout << "Tutors           : " << tutors.size() << "   Pending verifications: " << pendingVerif << "\n";
    cout << "Bookings         : " << bookings << "\n";
    cout << "Chat messages    : " << readLines("data/chat_messages.txt").size()
         << "   Workspaces: " << readLines("data/team_workspaces.txt").size()
         << "   Backups: " << countFiles("data/backups") << "\n";
    cout << "\n--- PLATFORM COMMISSION (" << commissionText() << " of every tutor booking) ---\n";
    cout << "Commission earned (tutor withdrew)      : " << money(paid * rate) << "\n";
    cout << "Commission pending (session completed)  : " << money(ready * rate) << "\n";
    cout << "Commission expected (booked, held)      : " << money(held * rate) << "\n";
}

// ------------------------------------------------------------ [8] audit log
void viewAudit() {
    vector<string> lines = readLines(AUDIT_FILE);
    cout << "\n--- ADMIN AUDIT LOG (latest 20 of " << lines.size() << ") ---\n";
    if (lines.empty()) { cout << "No admin actions recorded yet.\n"; return; }
    size_t start = lines.size() > 20 ? lines.size() - 20 : 0;
    for (size_t i = start; i < lines.size(); ++i) cout << " " << lines[i] << "\n";
}

// ------------------------------------------------------------ [9] announcements
void printAnnouncements(size_t count) {
    vector<string> lines = readLines(ANNOUNCE_FILE);
    if (lines.empty()) { cout << "No announcements.\n"; return; }
    size_t start = lines.size() > count ? lines.size() - count : 0;
    for (size_t i = start; i < lines.size(); ++i) {
        vector<string> f = split(lines[i]);
        if (f.size() < 3) continue;
        cout << " [" << f[0] << "] " << f[1] << ": " << f[2] << "\n";
    }
}

void announcementsMenu(const Session& admin) {
    while (true) {
        cout << "\n--- ANNOUNCEMENTS ---\n[1] Post an announcement\n[2] View recent announcements\n[3] Clear all\n[0] Back\n";
        int c = input::readMenuChoice();
        if (c == 0) return;
        if (c == 1) {
            string text = clean(input::readLine("Announcement: "));
            if (text.empty()) { cout << "Nothing posted.\n"; continue; }
            if (text.size() > 200) text = text.substr(0, 200);
            fs::create_directories("data");
            ofstream out(ANNOUNCE_FILE, ios::app);
            out << stamp() << "|" << clean(admin.username) << "|" << text << "\n";
            audit(admin.username, "ANNOUNCE", "all users", text);
            cout << "[ok] Posted. Every user will see it after login.\n";
        } else if (c == 2) {
            printAnnouncements(10);
        } else if (c == 3) {
            if (!input::confirm("Delete ALL announcements?")) continue;
            writeLinesAtomic(ANNOUNCE_FILE, vector<string>());
            audit(admin.username, "CLEAR_ANNOUNCEMENTS", "all users");
            cout << "[ok] Cleared.\n";
        } else if (c != input::INVALID) {
            cout << "Invalid choice.\n";
        }
    }
}

// ------------------------------------------------------------ [10] commission rate
void commissionMenu(const Session& admin) {
    cout << "\n--- PLATFORM COMMISSION ---\n";
    cout << "Current rate: " << commissionText() << " of every tutor booking.\n";
    cout << "Example: a PHP 1000.00 booking -> admin commission " << money(1000.0 * getCommissionRate())
         << ", tutor receives " << money(1000.0 * (1.0 - getCommissionRate())) << ".\n";
    string s = input::readLine("New commission percent (0-50, blank = cancel): ");
    if (s.empty()) { cout << "Unchanged.\n"; return; }
    char* end = nullptr;
    double pct = strtod(s.c_str(), &end);
    if (*end != '\0' || !isfinite(pct) || pct < 0.0 || pct > MAX_COMMISSION_PCT) {
        cout << "Please enter a number from 0 to 50.\n"; return;
    }
    pct = floor(pct * 10.0 + 0.5) / 10.0; // one decimal place
    string oldText = commissionText();
    ostringstream o;
    o << "commission=" << fixed << setprecision(1) << pct;
    ostringstream shown;
    shown << fixed << setprecision(1) << pct;
    if (!input::confirm("Change commission from " + oldText + " to " + shown.str() + "%?")) {
        cout << "Cancelled.\n"; return;
    }
    if (!writeLinesAtomic(SETTINGS_FILE, vector<string>(1, o.str()))) { cout << "Could not save settings.\n"; return; }
    audit(admin.username, "SET_COMMISSION", "platform", oldText + " -> " + commissionText());
    cout << "[ok] Commission is now " << commissionText() << ". It applies to all tutor bookings from now on.\n";
}

} // namespace

// ============================================================ public functions
bool isAccountSuspended(const string& username) {
    return isSuspendedIn(loadSuspended(), username);
}

double getCommissionRate() {
    for (const string& line : readLines(SETTINGS_FILE)) {
        if (line.rfind("commission=", 0) != 0) continue;
        char* end = nullptr;
        double pct = strtod(line.c_str() + 11, &end);
        if (end != line.c_str() + 11 && isfinite(pct) && pct >= 0.0 && pct <= MAX_COMMISSION_PCT) return pct / 100.0;
    }
    return DEFAULT_COMMISSION;
}

string commissionText() {
    ostringstream o;
    o << fixed << setprecision(1) << getCommissionRate() * 100.0;
    string s = o.str();
    if (s.size() > 2 && s.compare(s.size() - 2, 2, ".0") == 0) s.erase(s.size() - 2);
    return s + "%";
}

void showLatestAnnouncements(int count) {
    vector<string> lines = readLines(ANNOUNCE_FILE);
    if (lines.empty() || count <= 0) return;
    cout << "\n*** ANNOUNCEMENTS ***\n";
    printAnnouncements(static_cast<size_t>(count));
}

void runAdminPanel(Session& admin) {
    if (admin.role != "Admin") { cout << "Access denied: Admin role required.\n"; return; }
    bool running = true;
    while (running) {
        cout << "\n==============================================\n";
        cout << "  ADMIN PANEL  -  " << admin.username << "\n";
        cout << "  Platform commission: " << commissionText() << " of every tutor booking\n";
        cout << "==============================================\n";
        cout << "[1]  View / search users\n[2]  Change a user's role\n[3]  Suspend / reactivate an account\n"
             << "[4]  Delete an account\n[5]  Reset a user's password\n[6]  Adjust wallet balance\n"
             << "[7]  System statistics & commission earned\n[8]  Audit log\n[9]  Announcements\n"
             << "[10] Set commission rate\n[0]  Back to Dashboard\n";
        switch (input::readMenuChoice()) {
            case 1:  viewUsers(); break;
            case 2:  changeRole(admin); break;
            case 3:  toggleSuspend(admin); break;
            case 4:  deleteAccount(admin); break;
            case 5:  resetPassword(admin); break;
            case 6:  adjustWallet(admin); break;
            case 7:  showStatistics(); break;
            case 8:  viewAudit(); break;
            case 9:  announcementsMenu(admin); break;
            case 10: commissionMenu(admin); break;
            case 0:  running = false; break;
            case input::INVALID: break;
            default: cout << "Invalid choice.\n"; break;
        }
    }
}