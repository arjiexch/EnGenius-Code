#ifndef MESSAGING_AND_ONLINE_TUTOR_H // Prevents multiple inclusion of messaging_and_online_tutor.hpp
#define MESSAGING_AND_ONLINE_TUTOR_H // Marks MESSAGING_AND_ONLINE_TUTOR_H as defined

#include "user_accounts_security.hpp" // Provides Session struct for wallet updates
#include <string> // Enables string usage

// TEAM COLLABORATION & MESSAGING: Shared team workspace and direct/group messaging
void runWorkspaceAndMessagesModule(const std::string& username);

// ONLINE TUTOR: Tutor profiles, verifications, skill ratings, slot booking, and payment
void runOnlineTutorModule(Session& activeSession);

#endif // End of COMMS_H