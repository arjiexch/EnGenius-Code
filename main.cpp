#include "modules/user_accounts_security.hpp" // Auth, MFA, user profiles, privacy, and admin view
#include "modules/advancedcalculator.hpp"     // ENGINEERING CALCULATOR
#include "modules/messaging_and_online_tutor.hpp"     // TEAM COLLABORATION, MESSAGING & ONLINE TUTOR
#include "modules/ai_assistant.hpp"           // AI INTEGRATION (Formula & study assistant)
#include "modules/schedule_planner.hpp"       // OFFLINE MODE, NOTES & SCHEDULE PLANNER
#include "modules/cloud_storage.hpp"          // CLOUD STORAGE
#include "modules/spreadsheet.hpp"            // ENGINEERING FORMULA SHEET
#include "modules/input_utils.hpp"      
#include "modules/admin_panel.hpp"      // Shared safe input helpers
#include <iomanip>  // Provides fixed, setprecision, setw, left
#include <iostream> // Provides cout
#include <sstream>  // Provides ostringstream for money formatting
#include <string>   // Provides string, to_string

using namespace std; // Brings std names into main.cpp

namespace { // File-local dashboard helpers

// Menu numbers are named so a menu can be reordered without breaking the switch
enum MainMenuOption {
    MAIN_EXIT = 0,
    MAIN_LOGIN = 1,
    MAIN_SIGN_UP = 2
};

enum DashboardOption {
    DASH_LOGOUT = 0,
    DASH_CALCULATOR = 1,
    DASH_PLANNER = 2,
    DASH_CLOUD = 3,
    DASH_WORKSPACE = 4,
    DASH_TUTOR = 5,
    DASH_AI_HELPER = 6,
    DASH_SPREADSHEET = 7,
    DASH_PROFILE = 8,
    DASH_ADMIN = 9,
};

// Formats an amount as 0.00 without changing cout's formatting flags for other modules
string formatMoney(double amount) {
    ostringstream oss;
    oss << fixed << setprecision(2) << amount;
    return oss.str();
}

// Prints one aligned menu line such as "[1]  Label"
void printMenuItem(int number, const string& label) {
    cout << left << setw(5) << ("[" + to_string(number) + "]") << label << "\n";
}

// Draws the dashboard header and the menu options allowed for the user's role
void printDashboard(const Session& session) {
    const string divider(54, '=');
    cout << "\n" << divider << "\n";
    cout << " ENGENIUS SUITE | User: " << session.username
         << " | Role: " << session.role << "\n";
    cout << " Wallet: PHP " << formatMoney(session.walletBalance) << "\n";
    cout << divider << "\n";
    printMenuItem(DASH_CALCULATOR, "Advanced Engineering Calculator");
    printMenuItem(DASH_PLANNER,    "Offline Notes & Schedule Planner");
    printMenuItem(DASH_CLOUD,      "Cloud Storage (Backups, History, Sync)");
    printMenuItem(DASH_WORKSPACE,  "Team Workspace & Direct/Group Messages");
    printMenuItem(DASH_TUTOR,      "Online Tutor (Profiles, Booking, Pay, Rate)");
    printMenuItem(DASH_AI_HELPER,  "AI Integration (Engineering & Study Helper)");
    printMenuItem(DASH_SPREADSHEET,"Engineering Formula Sheet");
    printMenuItem(DASH_PROFILE,    "User Profile, Privacy & Safety");
    if (session.role == "Admin") {
        int waiting = pendingAdminRequests();
        printMenuItem(DASH_ADMIN, "Admin Panel" +
            (waiting > 0 ? " (" + to_string(waiting) + " request(s) waiting)" : string("")));
    }
    printMenuItem(DASH_LOGOUT,     "Logout");
}

// Displays main dashboard and routes every feature menu option
void showDashboard(Session& session) {
    bool running = true;
    showLoginNotices(session);
    while (running) {
        printDashboard(session);

        switch (input::readMenuChoice()) {
            case DASH_CALCULATOR:   runEngineeringCalculator(); break;
            case DASH_PLANNER:      runPlannerAndNotesModule(session.username); break;
            case DASH_CLOUD:        runCloudStorageModule(session.username); break;
            case DASH_WORKSPACE:    runWorkspaceAndMessagesModule(session.username); break;
            case DASH_TUTOR:        runOnlineTutorModule(session); break;
            case DASH_AI_HELPER:    runFormulaAssistantModule(); break;
            case DASH_SPREADSHEET:  runSpreadsheetModule(); break;
            case DASH_PROFILE:      manageProfileAndPrivacy(session); break;
            case DASH_ADMIN:
                if (session.role == "Admin") runAdminPanel(session);
                else cout << "Access denied: Admin role required.\n";
                break;
            case DASH_LOGOUT:
                session = Session{}; // Resets every field (username, role, bio, privacy, wallet, loggedIn)
                cout << "Logged out.\n";
                running = false;
                break;
            case input::INVALID:
                break; // readMenuChoice already explained the problem
            default:
                cout << "Unknown option.\n";
                break;
        }
    }
}

// Prints the Login / Sign Up / Exit banner
void printMainMenu() {
    cout << "   o--[====]-------------------------------------[====]--o\n";
    cout << "   |                                                     |\n";
    cout << "   |      _____       ____             _                 |\n";
    cout << "   |     | ____|_ __ / ___|  ___ _ __ (_)_   _ ___       |\n";
    cout << "   |     |  _| | '_ `| |  _ / _ ` '_ `| | | | / __|      |\n";
    cout << "   |     | |___| | | | |_| |  __/ | | | | |_| `__ `      |\n";
    cout << "   |     |_____|_| |_|`____|`___|_| |_|_|`__,_|___/      |\n";
    cout << "   |                                                     |\n";
    cout << "   |     -=[  E N G I N E E R I N G   T O O L S  ]=-     |\n";
    cout << "   |                v1.0  -  CPE Project                 |\n";
    cout << "   o--[====]-------------------------------------[====]--o\n";
    printMenuItem(MAIN_LOGIN,   "Login (with MFA)");
    printMenuItem(MAIN_SIGN_UP, "Sign Up");
    printMenuItem(MAIN_EXIT,    "Exit");
}

} // namespace

// Entry point: initializes files and runs Sign Up / Login / Exit menu
int main() {
    initAuthFiles();

    bool running = true;
    while (running) {
        printMainMenu();

        switch (input::readMenuChoice()) {
            case MAIN_LOGIN: {
                Session currentSession; // Fresh session for every login attempt
                if (loginUser(currentSession)) {
                    showDashboard(currentSession);
                }
                break;
            }
            case MAIN_SIGN_UP:
                if (registerUser()) {
                    cout << "You can now log in with your new account.\n";
                }
                break;
            case MAIN_EXIT:
                cout << "Exiting EnGenius. Goodbye!\n";
                running = false;
                break;
            case input::INVALID:
                break; // readMenuChoice already explained the problem
            default:
                cout << "Invalid choice.\n";
                break;
        }
    }

    return 0;
}