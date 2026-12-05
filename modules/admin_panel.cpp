#include "admin_panel.hpp"  // Declares runAdminPanel() and helpers
#include "input_utils.hpp"  // Shared safe input helpers
#include <algorithm> // Provides transform, find, remove
#include <cctype>    // Provides tolower
#include <cmath>     // Provides isfinite, floor
#include <cstdlib>   // Provides strtod
#include <ctime>     // Provides time, strftime
#include <filesystem>// Provides directory/file operations
#include <fstream>   // Provides ifstream and ofstream
#include <iomanip>   // Provides setw, fixed, setprecision, left
#include <iostream>  // Provides cout
#include <sstream>   // Provides ostringstream
#include <string>    // Provides string
#include <vector>    // Provides vector

using namespace std;
namespace fs = filesystem;

namespace { // Private admin helpers

const char* USERS_FILE      = "data/users.txt";
const char* SUSPENDED_FILE  = "data/suspended.txt";
const char* AUDIT_FILE      = "data/admin_audit.log";
const char* ANNOUNCE_FILE   = "data/announcements.txt";
const char* SETTINGS_FILE   = "data/settings.txt";
const char* REQUESTS_FILE   = "data/admin_requests.txt"; // when|user|status|decidedBy|seen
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

// ------------------------------------------------------------ admin access requests
struct AdminRequest {
    string when, user, status = "PENDING", by, seen = "0"; // status: PENDING, APPROVED or DENIED
};

vector<AdminRequest> loadRequests() {
    vector<AdminRequest> out;
    for (const string& line : readLines(REQUESTS_FILE)) {
        vector<string> f = split(line);
        if (f.size() < 2) continue;
        AdminRequest r;
        r.when = f[0]; r.user = f[1];
        if (f.size() > 2 && !f[2].empty()) r.status = f[2];
        if (f.size() > 3) r.by = f[3];
        if (f.size() > 4 && !f[4].empty()) r.seen = f[4];
        out.push_back(r);
    }
    return out;
}

bool saveRequests(const vector<AdminRequest>& list) {
    vector<string> lines;
    for (const AdminRequest& r : list)
        lines.push_back(r.when + "|" + r.user + "|" + r.status + "|" + r.by + "|" + r.seen);
    return writeLinesAtomic(REQUESTS_FILE, lines);
}

// Closes any pending request of a user (used when an admin promotes them directly)
void resolveRequests(const string& user, const string& status, const string& by) {
    vector<AdminRequest> list = loadRequests();
    bool changed = false;
    for (AdminRequest& r : list)
        if (r.user == user && r.status == "PENDING") { r.status = status; r.by = by; r.seen = "0"; changed = true; }
    if (changed) saveRequests(list);
}

// Removes every request of a user (used when the account is deleted)
void dropRequests(const string& user) {
    vector<AdminRequest> list = loadRequests(), keep;
    for (const AdminRequest& r : list) if (r.user != user) keep.push_back(r);
    if (keep.size() != list.size()) saveRequests(keep);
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
    if (newRole == "Admin") resolveRequests(target, "APPROVED", admin.username);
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
    dropRequests(target);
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

    string encoded = encodePassword(pw);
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

// ------------------------------------------------------------ [6] admin access requests
void requestsMenu(const Session& admin) {
    while (true) {
        vector<AdminRequest> reqs = loadRequests();
        vector<size_t> pending;
        for (size_t k = 0; k < reqs.size(); ++k) if (reqs[k].status == "PENDING") pending.push_back(k);

        cout << "\n--- ADMIN ACCESS REQUESTS ---\n";
        if (pending.empty()) { cout << "No pending requests.\n"; return; }
        vector<Row> users = loadUsers();
        for (size_t k = 0; k < pending.size(); ++k) {
            const AdminRequest& r = reqs[pending[k]];
            string role = "?";
            for (const Row& u : users) if (u[0] == r.user) role = u[2];
            cout << "  [" << (k + 1) << "] " << r.user << "  (current role: " << role << ")  requested on " << r.when << "\n";
        }
        int n = input::readMenuChoice("Request number (0 = back): ");
        if (n == 0) return;
        if (n < 1 || n > static_cast<int>(pending.size())) { if (n != input::INVALID) cout << "Invalid number.\n"; continue; }

        const size_t idx = pending[static_cast<size_t>(n - 1)];
        int ui = -1;
        for (size_t u = 0; u < users.size(); ++u) if (users[u][0] == reqs[idx].user) ui = static_cast<int>(u);
        if (ui < 0) {
            cout << "That account no longer exists. Request removed.\n";
            reqs.erase(reqs.begin() + static_cast<long>(idx));
            saveRequests(reqs);
            continue;
        }

        const string who = reqs[idx].user;
        cout << "\n" << who << " wants to become an Admin.\n[1] Approve\n[2] Deny\n[0] Cancel\n";
        int c = input::readMenuChoice();
        if (c == 1) {
            users[ui][2] = "Admin";
            if (!saveUsers(users)) { cout << "Could not save users.txt.\n"; continue; }
            reqs[idx].status = "APPROVED"; reqs[idx].by = admin.username; reqs[idx].seen = "0";
            saveRequests(reqs);
            audit(admin.username, "APPROVE_ADMIN", who);
            cout << "[ok] " << who << " is now an Admin (they will see the result when they log in).\n";
        } else if (c == 2) {
            reqs[idx].status = "DENIED"; reqs[idx].by = admin.username; reqs[idx].seen = "0";
            saveRequests(reqs);
            audit(admin.username, "DENY_ADMIN", who);
            cout << "[ok] Request from " << who << " denied.\n";
        } else {
            cout << "Cancelled.\n";
        }
    }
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
    cout << "Suspended        : " << loadSuspended().size() << "   Pending admin requests: " << pendingAdminRequests() << "\n";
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

bool submitAdminRequest(const string& username) {
    vector<AdminRequest> list = loadRequests();
    for (const AdminRequest& r : list) if (r.user == username && r.status == "PENDING") return true; // already waiting
    AdminRequest r;
    r.when = stamp(); r.user = clean(username);
    list.push_back(r);
    return saveRequests(list);
}

int pendingAdminRequests() {
    int n = 0;
    for (const AdminRequest& r : loadRequests()) if (r.status == "PENDING") ++n;
    return n;
}

void showLoginNotices(const Session& s) {
    showLatestAnnouncements(3);

    if (s.role == "Admin") {
        int n = pendingAdminRequests();
        if (n > 0) cout << "\n*** " << n << " admin access request(s) waiting for your approval. Open the Admin Panel, option [6]. ***\n";
    }

    vector<AdminRequest> reqs = loadRequests();
    bool changed = false;
    for (AdminRequest& r : reqs) {
        if (r.user != s.username) continue;
        if (r.status == "PENDING") {
            cout << "\nYour request to become an Admin is still waiting for approval.\n";
        } else if (r.seen != "1") {
            cout << "\nYour request to become an Admin was " << r.status << " by " << r.by << ".\n";
            r.seen = "1";
            changed = true;
        }
    }
    if (changed) saveRequests(reqs);
}

void runAdminPanel(Session& admin) {
    if (admin.role != "Admin") { cout << "Access denied: Admin role required.\n"; return; }
    bool running = true;
    while (running) {
        int waiting = pendingAdminRequests();
        cout << "\n==============================================\n";
        cout << "  ADMIN PANEL  -  " << admin.username << "\n";
        cout << "  Platform commission: " << commissionText() << " of every tutor booking\n";
        cout << "==============================================\n";
        cout << "[1]  View / search users\n[2]  Change a user's role\n[3]  Suspend / reactivate an account\n"
             << "[4]  Delete an account\n[5]  Reset a user's password\n"
             << "[6]  Admin access requests" << (waiting > 0 ? "  (" + to_string(waiting) + " waiting)" : string("")) << "\n"
             << "[7]  System statistics & commission earned\n[8]  Audit log\n[9]  Announcements\n"
             << "[10] Set commission rate\n[0]  Back to Dashboard\n";
        switch (input::readMenuChoice()) {
            case 1:  viewUsers(); break;
            case 2:  changeRole(admin); break;
            case 3:  toggleSuspend(admin); break;
            case 4:  deleteAccount(admin); break;
            case 5:  resetPassword(admin); break;
            case 6:  requestsMenu(admin); break;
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