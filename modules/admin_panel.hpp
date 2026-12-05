#ifndef ADMIN_PANEL_H // Prevents multiple inclusion of admin_panel.hpp
#define ADMIN_PANEL_H // Marks ADMIN_PANEL_H as defined

#include "user_accounts_security.hpp" // Provides Session
#include <string>

// ADMIN PANEL: Admin control center (users, roles, suspension, admin approvals, statistics,
// audit log, announcements, and the platform commission rate). Admin role only.
void runAdminPanel(Session& admin);

// ADMIN PANEL: True if the admin suspended this account (checked at login)
bool isAccountSuspended(const std::string& username);

// COMMISSION: Platform commission as a fraction (0.10 = 10%). Default 10%, set by the admin.
double getCommissionRate();

// COMMISSION: Printable percent such as "10%" or "12.5%"
std::string commissionText();

// ANNOUNCEMENTS: Prints the newest announcements
void showLatestAnnouncements(int count = 3);

// ADMIN APPROVAL: Called at sign-up when someone asks to become an Admin. Notifies the admins.
bool submitAdminRequest(const std::string& username);

// ADMIN APPROVAL: How many admin-access requests are waiting for a decision
int pendingAdminRequests();

// LOGIN NOTICES: Call once right after login. Shows announcements, "N requests waiting" for admins,
// and the approved/denied result to a user who asked for Admin access.
void showLoginNotices(const Session& session);

#endif // End of ADMIN_PANEL_H