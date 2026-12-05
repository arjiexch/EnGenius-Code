#ifndef ADMIN_PANEL_H // Prevents multiple inclusion of admin_panel.hpp
#define ADMIN_PANEL_H // Marks ADMIN_PANEL_H as defined

#include "user_accounts_security.hpp" // Provides Session
#include <string>

// ADMIN PANEL: Full admin control center (users, roles, suspension, wallets,
// statistics, audit log, announcements, and the platform commission rate)
void runAdminPanel(Session& admin);

// ADMIN PANEL: True if the admin suspended this account (checked at login)
bool isAccountSuspended(const std::string& username);

// COMMISSION: Platform commission as a fraction (0.10 = 10%). Default 10%, set by the admin.
double getCommissionRate();

// COMMISSION: Printable percent such as "10%" or "12.5%"
std::string commissionText();

// ANNOUNCEMENTS: Prints the newest announcements (call after login)
void showLatestAnnouncements(int count = 3);

#endif // End of ADMIN_PANEL_H