#include "user_accounts_security.hpp"    // Declares Session and auth functions
#include "admin_panel.hpp" // isAccountSuspended() and submitAdminRequest()
#include <algorithm>  // Provides transform
#include <cctype>     // Provides isalnum, tolower
#include <cstdint>    // Provides uint32_t, uint64_t for SHA-256
#include <cstdlib>    // Provides strtod
#include <filesystem> // Provides filesystem directory/file checks
#include <fstream>    // Provides ifstream and ofstream for file persistence
#include <functional> // Provides function for the per-file rename rules
#include <iomanip>    // Provides fixed, setprecision, setw, and left formatting
#include <iostream>   // Provides cin and cout for console I/O
#include <limits>     // Provides numeric_limits for input clearing
#include <random>     // Provides random_device, mt19937, and uniform_int_distribution
#include <sstream>    // Provides stringstream for pipe-delimited parsing
#include <string>     // Provides string
#include <vector>     // Provides vector for updating records

using namespace std; // Brings std names into auth.cpp
namespace fs = filesystem; // Short alias for std::filesystem

namespace { // Private helpers internal to auth.cpp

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

// ------------------------------------------------------------ password hashing
// New passwords are stored as   h1$<rounds>$<salt hex>$<hash hex>
// (salted PBKDF2-HMAC-SHA256). The saved text only has letters, digits and '$', so it can
// never contain the '|' file separator and can never corrupt users.txt.
// Old shift-cipher passwords are kept working: they are wrapped as  L1$<hex>  and are
// upgraded to the new format the next time that user logs in.
typedef vector<unsigned char> Bytes;

uint32_t rotr32(uint32_t x, unsigned n) { return (x >> n) | (x << (32 - n)); }

Bytes sha256(const Bytes& msg) {
    static const uint32_t K[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};

    Bytes data = msg;
    data.push_back(0x80);
    while (data.size() % 64 != 56) data.push_back(0);
    const uint64_t bits = static_cast<uint64_t>(msg.size()) * 8;
    for (int i = 7; i >= 0; --i) data.push_back(static_cast<unsigned char>((bits >> (8 * i)) & 0xFF));

    for (size_t off = 0; off < data.size(); off += 64) {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = (static_cast<uint32_t>(data[off + 4*i]) << 24) | (static_cast<uint32_t>(data[off + 4*i + 1]) << 16) |
                   (static_cast<uint32_t>(data[off + 4*i + 2]) << 8) | static_cast<uint32_t>(data[off + 4*i + 3]);
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = rotr32(w[i-15], 7) ^ rotr32(w[i-15], 18) ^ (w[i-15] >> 3);
            uint32_t s1 = rotr32(w[i-2], 17) ^ rotr32(w[i-2], 19) ^ (w[i-2] >> 10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
            uint32_t ch = (e & f) ^ (~e & g);
            uint32_t t1 = hh + S1 + ch + K[i] + w[i];
            uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
            uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t t2 = S0 + maj;
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    Bytes out;
    for (int i = 0; i < 8; ++i)
        for (int j = 3; j >= 0; --j) out.push_back(static_cast<unsigned char>((h[i] >> (8 * j)) & 0xFF));
    return out;
}

Bytes hmacSha256(Bytes key, const Bytes& msg) {
    if (key.size() > 64) key = sha256(key);
    key.resize(64, 0);
    Bytes inner(64), outer(64);
    for (size_t i = 0; i < 64; ++i) { inner[i] = key[i] ^ 0x36; outer[i] = key[i] ^ 0x5c; }
    inner.insert(inner.end(), msg.begin(), msg.end());
    Bytes innerHash = sha256(inner);
    outer.insert(outer.end(), innerHash.begin(), innerHash.end());
    return sha256(outer);
}

// PBKDF2-HMAC-SHA256, one 32-byte block
Bytes pbkdf2(const Bytes& password, const Bytes& salt, unsigned rounds) {
    Bytes first = salt;
    first.push_back(0); first.push_back(0); first.push_back(0); first.push_back(1);
    Bytes u = hmacSha256(password, first);
    Bytes t = u;
    for (unsigned i = 1; i < rounds; ++i) {
        u = hmacSha256(password, u);
        for (size_t k = 0; k < t.size(); ++k) t[k] ^= u[k];
    }
    return t;
}

string toHex(const Bytes& b) {
    static const char* d = "0123456789abcdef";
    string s;
    for (unsigned char c : b) { s.push_back(d[c >> 4]); s.push_back(d[c & 15]); }
    return s;
}

bool fromHex(const string& s, Bytes& out) {
    if (s.size() % 2 != 0) return false;
    out.clear();
    auto val = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        return -1;
    };
    for (size_t i = 0; i < s.size(); i += 2) {
        int hi = val(s[i]), lo = val(s[i + 1]);
        if (hi < 0 || lo < 0) return false;
        out.push_back(static_cast<unsigned char>(hi * 16 + lo));
    }
    return true;
}

vector<string> splitFieldsForHash(const string& s) {
    vector<string> f;
    string cur;
    for (char c : s) { if (c == '$') { f.push_back(cur); cur.clear(); } else cur.push_back(c); }
    f.push_back(cur);
    return f;
}

Bytes toBytes(const string& s) { return Bytes(s.begin(), s.end()); }

constexpr unsigned HASH_ROUNDS = 10000; // Slows down guessing; still instant for one login

// Builds the text that is saved in users.txt for a new password (fresh random salt every time)
string newPasswordRecord(const string& password) {
    static random_device rd;
    Bytes salt(16);
    for (unsigned char& b : salt) b = static_cast<unsigned char>(rd() & 0xFF);
    return "h1$" + to_string(HASH_ROUNDS) + "$" + toHex(salt) + "$" + toHex(pbkdf2(toBytes(password), salt, HASH_ROUNDS));
}

// Compares in constant time so timing cannot reveal how many characters matched
bool sameBytes(const Bytes& a, const Bytes& b) {
    if (a.size() != b.size()) return false;
    unsigned char diff = 0;
    for (size_t i = 0; i < a.size(); ++i) diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    return diff == 0;
}

// True if the typed password matches the saved text. 'legacy' becomes true when the account
// still uses the old shift cipher, so the caller can upgrade it.
bool verifyPassword(const string& typed, const string& stored, bool& legacy) {
    legacy = false;
    if (stored.rfind("h1$", 0) == 0) {
        vector<string> p = splitFieldsForHash(stored);
        if (p.size() != 4) return false;
        unsigned rounds = static_cast<unsigned>(strtoul(p[1].c_str(), nullptr, 10));
        Bytes salt, expected;
        if (rounds == 0 || rounds > 1000000 || !fromHex(p[2], salt) || !fromHex(p[3], expected)) return false;
        return sameBytes(pbkdf2(toBytes(typed), salt, rounds), expected);
    }
    legacy = true;
    const Bytes made = toBytes(transformCipher(typed, true));
    if (stored.rfind("L1$", 0) == 0) {
        Bytes old;
        return fromHex(stored.substr(3), old) && sameBytes(old, made);
    }
    return sameBytes(toBytes(stored), made); // very old record that was never converted
}

// ------------------------------------------------------------ text helpers
string lowerOf(string s) {
    transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(tolower(c)); });
    return s;
}

string trimmed(const string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

vector<string> splitFields(const string& s, char sep = '|') {
    vector<string> f;
    string cur;
    for (char c : s) {
        if (c == sep) { f.push_back(cur); cur.clear(); }
        else cur.push_back(c);
    }
    f.push_back(cur);
    return f;
}

string joinFields(const vector<string>& f, const string& sep = "|") {
    string o;
    for (size_t i = 0; i < f.size(); ++i) o += (i ? sep : string("")) + f[i];
    return o;
}

// Writes a file through a temp file, so a crash can never leave users.txt half-written
bool writeLinesAtomic(const string& path, const vector<string>& lines) {
    fs::create_directories("data");
    const string tmp = path + ".tmp";
    {
        ofstream out(tmp, ios::trunc);
        if (!out) return false;
        for (const string& l : lines) out << l << "\n";
        out.flush();
        if (!out) return false;
    }
    error_code ec;
    fs::rename(tmp, path, ec);
    return !ec;
}

// ------------------------------------------------------------ account rules
// Same username rule at sign-up and when renaming: 3-20 letters, digits, '_' or '-'
bool validUsername(const string& name) {
    if (name.size() < 3 || name.size() > 20) return false;
    for (unsigned char c : name) if (!isalnum(c) && c != '_' && c != '-') return false;
    return true;
}

// Returns true (and explains why) when a new password cannot be used
bool passwordProblem(const string& pw, string& why) {
    if (pw.size() < 4) { why = "Password must be at least 4 characters."; return true; }
    if (pw.size() > 128) { why = "Password is too long (max 128 characters)."; return true; }
    return false; // any characters are fine now, because only a safe hash is stored
}

// AUTH & SECURITY: Checks whether a username already exists in data/users.txt (ignores upper/lower case)
bool userExists(const string& targetUser) {
    ifstream in("data/users.txt"); // Open users database
    string line;
    const string wanted = lowerOf(targetUser);
    while (getline(in, line)) {
        if (line.empty()) continue;
        stringstream ss(line);
        string user;
        if (getline(ss, user, '|') && lowerOf(user) == wanted) {
            return true; // Duplicate username found
        }
    }
    return false;
}

// True if some OTHER account already uses this name (ignoring upper/lower case)
bool nameTakenByOther(const string& newName, const string& currentName) {
    ifstream in("data/users.txt");
    string line;
    const string wanted = lowerOf(newName);
    while (getline(in, line)) {
        if (line.empty()) continue;
        string user = splitFields(line)[0];
        if (user != currentName && lowerOf(user) == wanted) return true;
    }
    return false;
}

// True if at least one Admin account exists
bool hasAnyAdmin() {
    ifstream in("data/users.txt");
    string line;
    while (getline(in, line)) {
        vector<string> f = splitFields(line);
        if (f.size() > 2 && f[2] == "Admin") return true;
    }
    return false;
}

// True if this is the user's correct password
bool passwordMatches(const string& username, const string& password) {
    ifstream in("data/users.txt");
    string line;
    while (getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        vector<string> f = splitFields(line);
        if (f.size() > 1 && f[0] == username) { bool legacy = false; return verifyPassword(password, f[1], legacy); }
    }
    return false;
}

// Changes one column of one user's record in data/users.txt
bool setUserField(const string& username, size_t col, const string& value) {
    ifstream in("data/users.txt");
    if (!in.is_open()) return false;
    vector<string> lines;
    string line;
    bool found = false;
    while (getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        vector<string> f = splitFields(line);
        if (f.size() > col && f[0] == username) {
            f[col] = value;
            line = joinFields(f);
            found = true;
        }
        lines.push_back(line);
    }
    in.close();
    return found && writeLinesAtomic("data/users.txt", lines);
}

// ------------------------------------------------------------ one-time repair of users.txt
bool isRoleName(const string& r) { return r == "Student" || r == "Tutor" || r == "Admin" || r == "Engineer"; }

bool isNumberText(const string& t) {
    if (t.empty()) return false;
    char* end = nullptr;
    strtod(t.c_str(), &end);
    return *end == '\0';
}

// Runs at start-up. It
//  1. repairs accounts that the old cipher broke (a '|' inside the saved password split the line), and
//  2. wraps every old-style password as  L1$<hex>  so the file never has unsafe characters again.
// Nobody has to reset anything: the old password still works, and is upgraded at the next login.
void migrateUsersFile() {
    ifstream in("data/users.txt");
    if (!in.is_open()) return;
    vector<string> lines;
    string line;
    bool changed = false;
    while (getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        vector<string> f = splitFields(line);
        if (f.size() >= 4) {
            size_t k = 0; // index of the role field
            if (isRoleName(f[2]) && isNumberText(f[3])) k = 2;
            else for (size_t i = 3; i + 1 < f.size(); ++i)
                if (isRoleName(f[i]) && isNumberText(f[i + 1])) { k = i; break; }
            if (k >= 2) {
                vector<string> passParts(f.begin() + 1, f.begin() + static_cast<long>(k));
                string pw = joinFields(passParts, "|"); // glue the pieces of a broken password back together
                if (pw.rfind("h1$", 0) != 0 && pw.rfind("L1$", 0) != 0) pw = "L1$" + toHex(toBytes(pw));
                vector<string> fixed;
                fixed.push_back(f[0]);
                fixed.push_back(pw);
                fixed.insert(fixed.end(), f.begin() + static_cast<long>(k), f.end());
                string rebuilt = joinFields(fixed);
                if (rebuilt != line) { changed = true; line = rebuilt; }
            }
        }
        lines.push_back(line);
    }
    in.close();
    if (changed) writeLinesAtomic("data/users.txt", lines);
}

// AUTH & SECURITY: Prompts user to choose a role-based permission tier
string chooseRole() {
    int choice = 0; // Menu choice for role
    while (true) {
        cout << "\nSelect Role:\n";
        cout << "[1] Student\n";
        cout << "[2] Tutor\n";
        cout << "[3] Admin (needs approval from an existing admin)\n";
        cout << "[4] Engineer\n";
        cout << "Choice: ";
        if (cin >> choice) {
            cin.ignore(numeric_limits<streamsize>::max(), '\n');
            switch (choice) {
                case 1: return "Student";
                case 2: return "Tutor";
                case 3: return "Admin"; // registerUser turns this into an approval request
                case 4: return "Engineer";
                default: cout << "Invalid choice. Try again.\n";
            }
        } else {
            if (cin.eof()) return "Student"; // input closed: avoid an endless loop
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

// ------------------------------------------------------------ renaming an account
// The username is the key that links a person to their data. When it changes, every
// data file that stores it must change too, otherwise notes, bookings, messages,
// workspaces and shares would be orphaned.
typedef function<bool(vector<string>&)> LineFix; // edits one split line, returns true if it changed

// Replaces column i when it equals 'from'
bool atCol(vector<string>& f, size_t i, const string& from, const string& to) {
    if (i < f.size() && f[i] == from) { f[i] = to; return true; }
    return false;
}

// Replaces a name inside a comma list such as "alice,bob,carol"
bool inListCol(vector<string>& f, size_t i, const string& from, const string& to) {
    if (i >= f.size()) return false;
    vector<string> items = splitFields(f[i], ',');
    bool changed = false;
    for (string& it : items) if (it == from) { it = to; changed = true; }
    if (changed) f[i] = joinFields(items, ",");
    return changed;
}

// Replaces "key=from" with "key=to" (cloud_shares.txt uses key=value fields)
bool keyValCol(vector<string>& f, const string& key, const string& from, const string& to) {
    for (string& x : f) if (x == key + "=" + from) { x = key + "=" + to; return true; }
    return false;
}

// Renames 'from' to 'to' in every data file. All new files are written first, and only
// when every write succeeded are they moved into place.
bool renameAccountEverywhere(const string& from, const string& to, string& error) {
    const string F = from, T = to;
    const string chatFrom = "D:" + lowerOf(from), chatTo = "D:" + lowerOf(to);

    vector<pair<string, LineFix> > fixes;
    fixes.push_back({"data/notes.txt",           [=](vector<string>& f) { return atCol(f, 0, F, T); }});
    fixes.push_back({"data/schedule.txt",        [=](vector<string>& f) { return atCol(f, 0, F, T); }});
    fixes.push_back({"data/workspace.txt",       [=](vector<string>& f) { return atCol(f, 0, F, T); }});
    fixes.push_back({"data/tutors.txt",          [=](vector<string>& f) { return atCol(f, 8, F, T); }});
    fixes.push_back({"data/tutor_bookings.txt",  [=](vector<string>& f) { return atCol(f, 0, F, T); }});
    fixes.push_back({"data/tutor_reviews.txt",   [=](vector<string>& f) { return atCol(f, 1, F, T); }});
    fixes.push_back({"data/team_workspaces.txt", [=](vector<string>& f) {
        bool a = atCol(f, 1, F, T), b = inListCol(f, 2, F, T); return a || b; }});
    fixes.push_back({"data/team_items.txt",      [=](vector<string>& f) {
        bool a = atCol(f, 3, F, T), b = atCol(f, 5, F, T); return a || b; }});
    fixes.push_back({"data/chat_messages.txt",   [=](vector<string>& f) {
        bool a = atCol(f, 3, F, T);
        bool b = (f.size() > 2 && f[2] == "D") ? atCol(f, 4, F, T) : false; // target is a person only in direct chats
        return a || b; }});
    fixes.push_back({"data/chat_groups.txt",     [=](vector<string>& f) {
        bool a = atCol(f, 1, F, T), b = inListCol(f, 2, F, T); return a || b; }});
    fixes.push_back({"data/chat_read.txt",       [=](vector<string>& f) {
        bool a = atCol(f, 0, F, T), b = atCol(f, 1, chatFrom, chatTo); return a || b; }});
    fixes.push_back({"data/cloud_shares.txt",    [=](vector<string>& f) {
        bool a = keyValCol(f, "owner", F, T), b = keyValCol(f, "shared_with", F, T); return a || b; }});
    fixes.push_back({"data/messages.txt",        [=](vector<string>& f) { // old format: type|sender|target|text
        bool a = atCol(f, 1, F, T);
        bool b = (!f.empty() && lowerOf(f[0]).rfind("g", 0) != 0) ? atCol(f, 2, F, T) : false;
        return a || b; }});
    fixes.push_back({"data/suspended.txt",       [=](vector<string>& f) { return atCol(f, 0, F, T); }});
    fixes.push_back({"data/announcements.txt",   [=](vector<string>& f) { return atCol(f, 1, F, T); }});
    fixes.push_back({"data/admin_requests.txt",  [=](vector<string>& f) {
        bool a = atCol(f, 1, F, T), b = atCol(f, 3, F, T); return a || b; }});
    fixes.push_back({"data/users.txt",           [=](vector<string>& f) { return atCol(f, 0, F, T); }}); // last

    vector<pair<string, string> > staged; // temp file -> final file
    auto discard = [&]() { for (auto& s : staged) { error_code ec; fs::remove(s.first, ec); } };

    for (auto& entry : fixes) {
        ifstream in(entry.first);
        if (!in.is_open()) continue; // that file was never created, nothing to change
        vector<string> out;
        string line;
        bool changed = false;
        while (getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty()) {
                vector<string> f = splitFields(line);
                if (entry.second(f)) { changed = true; line = joinFields(f); }
            }
            out.push_back(line);
        }
        in.close();
        if (!changed) continue;

        const string tmp = entry.first + ".tmp";
        {
            ofstream o(tmp, ios::trunc);
            for (const string& l : out) o << l << "\n";
            o.flush();
            if (!o) { error = "Could not write " + entry.first; discard(); return false; }
        }
        staged.push_back({tmp, entry.first});
    }

    for (auto& s : staged) {
        error_code ec;
        fs::rename(s.first, s.second, ec);
        if (ec) { error = "Could not update " + s.second + ": " + ec.message(); return false; }
    }
    return true;
}

// PROFILE: Change password (asks for the current one first)
void changePassword(Session& s) {
    cout << "\n--- CHANGE PASSWORD ---\n";
    string current, fresh, again, why;
    cout << "Current password: ";
    getline(cin, current);
    if (!passwordMatches(s.username, current)) { cout << "Incorrect password.\n"; return; }

    cout << "New password (min 4 characters): ";
    getline(cin, fresh);
    if (passwordProblem(fresh, why)) { cout << why << "\n"; return; }
    if (fresh == current) { cout << "The new password must be different from the current one.\n"; return; }
    cout << "Type the new password again: ";
    getline(cin, again);
    if (again != fresh) { cout << "The two passwords do not match. Password not changed.\n"; return; }

    if (!setUserField(s.username, 1, newPasswordRecord(fresh))) { cout << "Could not save the new password.\n"; return; }
    cout << "Password changed. Use it the next time you log in.\n";
}

// PROFILE: Change username everywhere (asks for the password first)
void changeUsername(Session& s) {
    cout << "\n--- CHANGE USERNAME ---\n";
    cout << "Current username: " << s.username << "\n";
    string pw;
    cout << "Enter your password to confirm: ";
    getline(cin, pw);
    if (!passwordMatches(s.username, pw)) { cout << "Incorrect password.\n"; return; }

    string name;
    cout << "New username (3-20 letters, numbers, _ or -; blank = cancel): ";
    getline(cin, name);
    name = trimmed(name);
    if (name.empty()) { cout << "Cancelled.\n"; return; }
    if (name == s.username) { cout << "That is already your username.\n"; return; }
    if (!validUsername(name)) { cout << "Invalid username. Use 3-20 letters, numbers, '_' or '-'.\n"; return; }
    if (nameTakenByOther(name, s.username)) { cout << "That username is already taken.\n"; return; }

    cout << "Your notes, schedule, bookings, messages, workspaces and shares will move to the new name.\n";
    cout << "Change '" << s.username << "' to '" << name << "'? (y/N): ";
    string ans;
    getline(cin, ans);
    if (trimmed(ans).empty() || (trimmed(ans)[0] != 'y' && trimmed(ans)[0] != 'Y')) { cout << "Cancelled.\n"; return; }

    string error;
    if (!renameAccountEverywhere(s.username, name, error)) {
        cout << "Username not changed. " << error << "\n";
        return;
    }
    cout << "Username changed from '" << s.username << "' to '" << name << "'.\n";
    s.username = name;
}

} // namespace

// AUTH & SECURITY: Turns a password into the safe text saved in users.txt (used by the admin password reset)
string encodePassword(const string& plain) {
    return newPasswordRecord(plain); // salted hash; safe to store
}

// AUTH & SECURITY: Creates data folders and seeds default accounts if missing
void initAuthFiles() {
    fs::create_directories("data");         // Create main data folder
    fs::create_directories("data/backups"); // Create backup folder for cloud vault

    if (!fs::exists("data/mfa_inbox.txt")) { // Create MFA inbox file
        ofstream mfa("data/mfa_inbox.txt");
    }

    migrateUsersFile(); // repair accounts broken by the old cipher and wrap old passwords
}

// AUTH & SECURITY: Creates a new user account with encoded password, role, and profile
bool registerUser() {
    string username, password, bio;
    cout << "\n--- Sign Up ---\n";
    cout << "Enter username (3-20 letters, numbers, _ or -): ";
    getline(cin >> ws, username);
    username = trimmed(username);

    if (!validUsername(username)) {
        cout << "Invalid username. Use 3-20 letters, numbers, '_' or '-'.\n";
        return false;
    }
    if (userExists(username)) {
        cout << "That username is already taken.\n";
        return false;
    }

    cout << "Create password (min 4 characters): ";
    getline(cin, password);
    string why;
    if (passwordProblem(password, why)) {
        cout << why << "\n";
        return false;
    }

    string requestedRole = chooseRole(); // Role the person asked for
    string role = requestedRole;
    bool wantsAdmin = (requestedRole == "Admin");
    bool firstAdmin = false;
    if (wantsAdmin) {
        if (!hasAnyAdmin()) {
            firstAdmin = true; // Nobody can approve yet, so the very first admin account is allowed
            cout << "\nNo administrator exists yet, so this first account becomes the Admin.\n";
        } else {
            role = "Student"; // Works as a Student until an admin approves
            cout << "\nAdmin access needs approval from an existing admin.\n"
                 << "Your account will start as a Student, and the admins will be notified of your request.\n";
        }
    }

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

    out << username << "|" << newPasswordRecord(password) << "|"
        << role << "|" << fixed << setprecision(2) << startingBalance
        << "|" << bio << "|0\n";
    out.close();

    cout << "Account created for '" << username << "' as [" << role << "]!\n";
    if (wantsAdmin && !firstAdmin) {
        submitAdminRequest(username); // Admins see this as a notification when they log in
        cout << "Your request to become an Admin was sent. You will see the result when you log in.\n";
    }
    return true;
}

// AUTH & SECURITY: Logs in user with encoded password check + 6-digit MFA verification
bool loginUser(Session& activeSession) {
    string username, password;
    cout << "\n--- Login ---\n";
    cout << "Username: ";
    getline(cin >> ws, username);
    username = trimmed(username); // a stray space after the name must not block the login
    cout << "Password: ";
    getline(cin, password);

    ifstream in("data/users.txt");
    if (!in.is_open()) {
        cout << "Could not open users database.\n";
        return false;
    }

    string line;
    bool found = false;
    bool legacyMatch = false; // true when the account still has an old-style password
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
            bool legacy = false;
            if (u == username && verifyPassword(password, p, legacy)) {
                found = true;
                legacyMatch = legacy;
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

    if (legacyMatch) setUserField(username, 1, newPasswordRecord(password)); // upgrade old password to a hash

    cout << "\nWelcome, " << activeSession.username << " (" << activeSession.role << ")!\n";
    return true;
}

// AUTH & PROFILES: Displays and updates profile bio, privacy, password, and username
void manageProfileAndPrivacy(Session& activeSession) {
    int choice = -1;
    while (choice != 0) {
        cout << "\n--- USER PROFILE, PRIVACY & SAFETY ---\n";
        cout << left << setw(22) << "Username:" << activeSession.username << "\n";
        cout << left << setw(22) << "Role:" << activeSession.role << "\n";
        cout << left << setw(22) << "Profile Bio:"
             << (activeSession.privateProfile ? "[Hidden - Private Mode]" : activeSession.profileBio) << "\n";
        cout << left << setw(22) << "Privacy Mode:"
             << (activeSession.privateProfile ? "Private (ON)" : "Standard (OFF)") << "\n";
        cout << left << setw(22) << "Credential Cipher:" << "Salted SHA-256 hash (PBKDF2)\n";
        cout << left << setw(22) << "Wallet Balance:" << "PHP " << fixed << setprecision(2)
             << activeSession.walletBalance << "\n";
        cout << "\n[1] Update Profile Bio\n";
        cout << "[2] Toggle Privacy Mode\n";
        cout << "[3] Top Up Wallet\n"; // Custom amount now entered after choosing this option
        cout << "[4] Change Password\n";
        cout << "[5] Change Username\n";
        cout << "[0] Back to Dashboard\n";
        cout << "Choice: ";

        if (!(cin >> choice)) {
            if (cin.eof()) return; // input closed: leave instead of looping forever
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
        } else if (choice == 4) {
            changePassword(activeSession);
        } else if (choice == 5) {
            changeUsername(activeSession);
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

    return writeLinesAtomic("data/users.txt", lines);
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

    return writeLinesAtomic("data/users.txt", lines);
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