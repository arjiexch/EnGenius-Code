#include "cloud_storage.hpp" // Declares runCloudStorageModule()
#include "input_utils.hpp"   // Shared safe input helpers
#include <algorithm>  // Provides sort, transform
#include <cctype>     // Provides isalnum, tolower
#include <cstdint>    // Provides uintmax_t
#include <ctime>      // Provides time, tm, strftime
#include <filesystem> // Provides filesystem directory/file operations
#include <fstream>    // Provides ifstream and ofstream
#include <iomanip>    // Provides setw, left, right
#include <iostream>   // Provides cin and cout
#include <map>        // Provides map for parsing share records
#include <sstream>    // Provides stringstream
#include <string>     // Provides string
#include <vector>     // Provides vector

using namespace std;       // Brings std names into cloud_storage.cpp
namespace fs = filesystem; // Short alias for std::filesystem

namespace { // Private cloud vault helpers

const fs::path DATA_DIR = "data";
const fs::path BACKUP_DIR = DATA_DIR / "backups";
const fs::path HISTORY_LOG = BACKUP_DIR / "version_history.log";
const fs::path SHARES_FILE = DATA_DIR / "cloud_shares.txt";

// CLOUD STORAGE: Only these files may be backed up, restored, or shared.
// A fixed list keeps users from typing paths such as "../something" or
// restoring over sensitive files like data/users.txt or data/mfa_inbox.txt.
const vector<string> DATA_FILES = {
    "notes.txt",
    "schedule.txt",
    "workspace.txt",
    "messages.txt",
    "tutor_bookings.txt",
    "formula_sheet.csv"
};

constexpr size_t HISTORY_LINES_SHOWN = 15; // Newest log lines displayed

struct Snapshot {
    string name;
    uintmax_t size = 0;
    fs::file_time_type modified;
};

// CLOUD STORAGE: Generates timestamp string YYYYMMDD_HHMMSS for versioned snapshots
string currentTimestamp() {
    time_t now = time(nullptr);
    tm tmBuf{};
#if defined(_WIN32)
    localtime_s(&tmBuf, &now);
#else
    localtime_r(&now, &tmBuf);
#endif
    char buf[32];
    strftime(buf, sizeof(buf), "%Y%m%d_%H%M%S", &tmBuf);
    return string(buf);
}

// CLOUD STORAGE: Makes a username safe to embed in a file name (blocks "../" tricks)
string sanitizeForFilename(const string& text) {
    string out;
    for (unsigned char ch : text) {
        out.push_back((isalnum(ch) || ch == '-') ? static_cast<char>(ch) : '-');
    }
    return out.empty() ? "user" : out;
}

// CLOUD STORAGE: Replaces characters that would break the pipe-delimited log/share records
string sanitizeField(string text) {
    for (char& ch : text) {
        if (ch == '|' || ch == '\n' || ch == '\r') ch = '/';
    }
    return text;
}

// CLOUD STORAGE: Parses a whole number from text; rejects trailing junk such as "3abc"
bool parseInt(const string& text, int& out) {
    istringstream iss(text);
    return (iss >> out) && (iss >> ws).eof();
}

// CLOUD STORAGE: Appends one line to data/backups/version_history.log
void logHistory(const string& mode, const string& username,
                const string& source, const string& snapshot) {
    error_code ec;
    fs::create_directories(BACKUP_DIR, ec);
    ofstream log(HISTORY_LOG, ios::app);
    if (log.is_open()) {
        log << currentTimestamp() << " | mode=" << mode
            << " | user=" << sanitizeField(username)
            << " | source=" << source
            << " | snapshot=" << snapshot << "\n";
    }
}

// CLOUD STORAGE: Creates a versioned snapshot in data/backups/ and logs it.
// Never overwrites an older snapshot, even when two backups happen in the same second.
bool createVersionBackup(const string& username, const string& fileName, const string& modeLabel) {
    const fs::path src = DATA_DIR / fileName;
    error_code ec;

    if (!fs::is_regular_file(src, ec)) {
        cout << "[CLOUD STORAGE] Skipped (file not found): " << src.generic_string() << "\n";
        return false;
    }

    fs::create_directories(BACKUP_DIR, ec);
    if (ec) {
        cout << "[CLOUD STORAGE] Could not create backup folder: " << ec.message() << "\n";
        return false;
    }

    const string base = src.stem().string() + "_" + sanitizeForFilename(username) + "_" + currentTimestamp();
    const string ext = src.extension().string();
    fs::path dest = BACKUP_DIR / (base + ext);
    for (int n = 1; fs::exists(dest, ec); ++n) {
        dest = BACKUP_DIR / (base + "-" + to_string(n) + ext);
    }

    fs::copy_file(src, dest, fs::copy_options::none, ec);
    if (ec) {
        cout << "[CLOUD STORAGE] Backup failed: " << ec.message() << "\n";
        return false;
    }

    logHistory(modeLabel, username, src.generic_string(), dest.filename().string());
    cout << "[CLOUD STORAGE] " << modeLabel << " saved: " << dest.generic_string() << "\n";
    return true;
}

// CLOUD STORAGE: Reads all snapshots from data/backups/, newest first
vector<Snapshot> loadSnapshots() {
    vector<Snapshot> snapshots;
    error_code ec;
    if (!fs::is_directory(BACKUP_DIR, ec)) return snapshots;

    for (fs::directory_iterator it(BACKUP_DIR, ec), end; !ec && it != end; it.increment(ec)) {
        error_code entryEc;
        if (!it->is_regular_file(entryEc)) continue;
        if (it->path().filename() == HISTORY_LOG.filename()) continue; // Skip the log itself

        Snapshot s;
        s.name = it->path().filename().string();
        s.size = it->file_size(entryEc);
        s.modified = it->last_write_time(entryEc);
        snapshots.push_back(s);
    }

    sort(snapshots.begin(), snapshots.end(), [](const Snapshot& a, const Snapshot& b) {
        if (a.modified != b.modified) return a.modified > b.modified;
        return a.name > b.name;
    });
    return snapshots;
}

// CLOUD STORAGE: Prints a numbered table of snapshots
void printSnapshotTable(const vector<Snapshot>& snapshots) {
    cout << left << setw(5) << "#" << setw(48) << "Snapshot File"
         << right << setw(10) << "Size (B)" << "\n";
    cout << string(63, '-') << "\n";
    for (size_t i = 0; i < snapshots.size(); ++i) {
        cout << left << setw(5) << (i + 1) << setw(48) << snapshots[i].name
             << right << setw(10) << snapshots[i].size << "\n";
    }
    cout << left;
}

// CLOUD STORAGE: Lists backup snapshots and shows the most recent version history entries
void listBackupsAndHistory() {
    cout << "\n--- CLOUD STORAGE: SNAPSHOTS & VERSION HISTORY ---\n";

    const vector<Snapshot> snapshots = loadSnapshots();
    if (snapshots.empty()) {
        cout << "No backup snapshots yet.\n";
    } else {
        printSnapshotTable(snapshots);
    }

    ifstream log(HISTORY_LOG);
    if (!log.is_open()) return;

    vector<string> lines;
    string line;
    while (getline(log, line)) {
        if (!line.empty()) lines.push_back(line);
    }
    if (lines.empty()) return;

    const size_t first = (lines.size() > HISTORY_LINES_SHOWN) ? lines.size() - HISTORY_LINES_SHOWN : 0;
    cout << "\n--- Version & Sync Log (latest " << (lines.size() - first)
         << " of " << lines.size() << ") ---\n";
    for (size_t i = first; i < lines.size(); ++i) {
        cout << " * " << lines[i] << "\n";
    }
}

// CLOUD STORAGE: Shows the allowed data files and returns the one the user picks ("" = cancelled)
string chooseDataFile(const string& prompt) {
    cout << "\nAvailable data files:\n";
    for (size_t i = 0; i < DATA_FILES.size(); ++i) {
        error_code ec;
        const bool exists = fs::is_regular_file(DATA_DIR / DATA_FILES[i], ec);
        cout << " [" << (i + 1) << "] " << DATA_FILES[i]
             << (exists ? "" : "  (not created yet)") << "\n";
    }
    const int pick = input::readMenuChoice(prompt + " (0 = cancel): ");
    if (pick < 1 || pick > static_cast<int>(DATA_FILES.size())) return "";
    return DATA_FILES[static_cast<size_t>(pick - 1)];
}

// CLOUD STORAGE: Backs up one data file chosen from the list
void manualBackup(const string& username) {
    const string file = chooseDataFile("File to back up");
    if (file.empty()) {
        cout << "Backup cancelled.\n";
        return;
    }
    createVersionBackup(username, file, "MANUAL_BACKUP");
}

// CLOUD STORAGE: Backs up every data file that currently exists
void autoBackupAll(const string& username) {
    int saved = 0;
    for (const string& file : DATA_FILES) {
        error_code ec;
        if (fs::is_regular_file(DATA_DIR / file, ec) &&
            createVersionBackup(username, file, "AUTO_BACKUP")) {
            ++saved;
        }
    }
    cout << "[CLOUD STORAGE] Auto-backup finished: " << saved << " file(s) saved.\n";
}

// CLOUD STORAGE: Guesses which data file a snapshot came from ("notes_alice_2026..." -> notes.txt)
int suggestTargetIndex(const string& snapshotName) {
    int best = -1;
    size_t bestLen = 0;
    for (size_t i = 0; i < DATA_FILES.size(); ++i) {
        const string prefix = fs::path(DATA_FILES[i]).stem().string() + "_";
        if (snapshotName.rfind(prefix, 0) == 0 && prefix.size() > bestLen) {
            best = static_cast<int>(i);
            bestLen = prefix.size();
        }
    }
    return best;
}

// CLOUD STORAGE: Restores a numbered snapshot over one of the allowed data files.
// A safety snapshot of the current file is taken first so a restore can be undone.
void restoreSnapshot(const string& username) {
    cout << "\n--- RESTORE SNAPSHOT ---\n";
    const vector<Snapshot> snapshots = loadSnapshots();
    if (snapshots.empty()) {
        cout << "No backup snapshots available.\n";
        return;
    }
    printSnapshotTable(snapshots);

    const int pick = input::readMenuChoice("Snapshot number to restore (0 = cancel): ");
    if (pick < 1 || pick > static_cast<int>(snapshots.size())) {
        cout << "Restore cancelled.\n";
        return;
    }
    const Snapshot& snap = snapshots[static_cast<size_t>(pick - 1)];

    const int suggested = suggestTargetIndex(snap.name);
    cout << "\nRestore to which file?\n";
    for (size_t i = 0; i < DATA_FILES.size(); ++i) {
        cout << " [" << (i + 1) << "] " << DATA_FILES[i] << "\n";
    }
    string targetPrompt = "Target number (0 = cancel";
    if (suggested >= 0) targetPrompt += ", Enter = " + to_string(suggested + 1);
    targetPrompt += "): ";

    const string answer = input::readLine(targetPrompt);
    int target = 0;
    if (answer.empty() && suggested >= 0) {
        target = suggested + 1;
    } else if (!parseInt(answer, target)) {
        target = 0;
    }
    if (target < 1 || target > static_cast<int>(DATA_FILES.size())) {
        cout << "Restore cancelled.\n";
        return;
    }

    const string targetName = DATA_FILES[static_cast<size_t>(target - 1)];
    const fs::path src = BACKUP_DIR / snap.name;
    const fs::path dest = DATA_DIR / targetName;

    if (!input::confirm("This will overwrite " + dest.generic_string() +
                        " (a safety backup is made first). Continue?")) {
        cout << "Restore cancelled.\n";
        return;
    }

    error_code ec;
    if (fs::is_regular_file(dest, ec)) {
        if (!createVersionBackup(username, targetName, "PRE_RESTORE")) {
            cout << "[CLOUD STORAGE] Could not create the safety backup. Restore aborted.\n";
            return;
        }
    }

    fs::create_directories(DATA_DIR, ec);
    fs::copy_file(src, dest, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        cout << "[CLOUD STORAGE] Restore failed: " << ec.message() << "\n";
        return;
    }

    logHistory("RESTORE", username, dest.generic_string(), snap.name);
    cout << "[CLOUD STORAGE] Restored '" << snap.name << "' -> '" << dest.generic_string() << "'\n";
}

// CLOUD STORAGE: Records a sharing permission and marks it synced in the local manifest
void shareFile(const string& username) {
    const string file = chooseDataFile("File to share");
    if (file.empty()) {
        cout << "Sharing cancelled.\n";
        return;
    }

    error_code ec;
    if (!fs::is_regular_file(DATA_DIR / file, ec)) {
        cout << "[CLOUD STORAGE] That file does not exist yet, so there is nothing to share.\n";
        return;
    }

    const string recipient = sanitizeField(input::readLine("Share with user/role (e.g., tutor1 or Team): "));
    if (recipient.empty()) {
        cout << "[CLOUD STORAGE] Recipient cannot be empty.\n";
        return;
    }
    if (recipient == username) {
        cout << "[CLOUD STORAGE] You already own this file.\n";
        return;
    }

    string perm = input::readLine("Permission (Read / Edit) [Read]: ");
    transform(perm.begin(), perm.end(), perm.begin(),
              [](unsigned char c) { return static_cast<char>(tolower(c)); });
    if (perm.empty() || perm == "read") {
        perm = "Read";
    } else if (perm == "edit") {
        perm = "Edit";
    } else {
        cout << "[CLOUD STORAGE] Permission must be Read or Edit.\n";
        return;
    }

    fs::create_directories(DATA_DIR, ec);
    ofstream out(SHARES_FILE, ios::app);
    if (!out.is_open()) {
        cout << "[CLOUD STORAGE] Could not write the sharing manifest.\n";
        return;
    }
    out << currentTimestamp() << "|owner=" << sanitizeField(username)
        << "|file=" << file << "|shared_with=" << recipient
        << "|perm=" << perm << "|sync=SYNCED_LOCAL\n";
    cout << "[CLOUD STORAGE] Shared '" << file << "' with '" << recipient
         << "' (" << perm << ") and marked synced.\n";
}

// CLOUD STORAGE: Parses "time|key=value|key=value..." into a lookup table
map<string, string> parseShareLine(const string& line) {
    map<string, string> fields;
    stringstream ss(line);
    string part;
    bool first = true;
    while (getline(ss, part, '|')) {
        if (first) {
            fields["time"] = part;
            first = false;
            continue;
        }
        const size_t eq = part.find('=');
        if (eq != string::npos) {
            fields[part.substr(0, eq)] = part.substr(eq + 1);
        }
    }
    return fields;
}

// CLOUD STORAGE: Lists shares the user owns or that were shared with them
void viewShares(const string& username) {
    cout << "\n--- MY FILE SHARES ---\n";
    ifstream in(SHARES_FILE);
    if (!in.is_open()) {
        cout << "No shares recorded yet.\n";
        return;
    }

    cout << left << setw(17) << "Date" << setw(20) << "File" << setw(22) << "Owner"
         << setw(22) << "Shared With" << setw(8) << "Perm" << "Sync\n";
    cout << string(98, '-') << "\n";

    bool any = false;
    string line;
    while (getline(in, line)) {
        if (line.empty()) continue;
        map<string, string> f = parseShareLine(line);
        if (f["owner"] != username && f["shared_with"] != username) continue;
            cout << left << setw(17) << f["time"] << setw(20) << f["file"] << setw(22) << f["owner"]
             << setw(22) << f["shared_with"] << setw(8) << f["perm"] << f["sync"] << "\n";
        any = true;
    }
    if (!any) cout << "You have no shares yet.\n";
}

} // namespace

// CLOUD STORAGE: Interactive menu for backups, auto-backup, restore, sharing, and sync
void runCloudStorageModule(const string& username) {
    bool running = true;
    while (running) {
        cout << "\n--- CLOUD STORAGE VAULT ---\n";
        cout << "[1] Backup a Data File\n";
        cout << "[2] Auto-Backup All Data Files (notes, schedule, workspace, messages, bookings)\n";
        cout << "[3] View Backups, Version History & Sync Log\n";
        cout << "[4] Restore a Snapshot\n";
        cout << "[5] Share a File (Permissions & Cross-Device Sync)\n";
        cout << "[6] View My Shares\n";
        cout << "[0] Back to Dashboard\n";

        switch (input::readMenuChoice()) {
            case 1: manualBackup(username); break;
            case 2: autoBackupAll(username); break;
            case 3: listBackupsAndHistory(); break;
            case 4: restoreSnapshot(username); break;
            case 5: shareFile(username); break;
            case 6: viewShares(username); break;
            case 0: running = false; break;
            case input::INVALID: break; // readMenuChoice already explained the problem
            default: cout << "Invalid choice.\n"; break;
        }
    }
}