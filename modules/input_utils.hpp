#ifndef INPUT_UTILS_H // Prevents multiple inclusion of input_utils.hpp
#define INPUT_UTILS_H // Marks INPUT_UTILS_H as defined

#include <iostream> // Provides cin and cout
#include <limits>   // Provides numeric_limits
#include <string>   // Provides string

// INPUT HELPERS: Shared, header-only console input utilities so every module
// handles bad input, blank lines, and end-of-input (Ctrl+D / Ctrl+Z) the same way.
namespace input {

// Returned by readMenuChoice() when the user typed something that is not a number
constexpr int INVALID = -1;

// Discards everything left on the current input line
inline void discardLine() {
    std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
}

// Prompts for a menu number.
//  - Valid number  -> returns it (and discards the rest of the line)
//  - Not a number  -> prints a hint and returns INVALID
//  - End of input  -> returns 0 so every menu treats it as "Back / Exit"
//                     (prevents an infinite loop when input is closed or piped)
inline int readMenuChoice(const std::string& prompt = "Choice: ") {
    std::cout << prompt;
    int value = 0;
    if (std::cin >> value) {
        discardLine();
        return value;
    }
    if (std::cin.eof()) {
        return 0;
    }
    std::cin.clear();
    discardLine();
    std::cout << "Please enter a valid number.\n";
    return INVALID;
}

// Removes leading and trailing whitespace
inline std::string trim(const std::string& s) {
    const char* whitespace = " \t\r\n";
    const std::size_t start = s.find_first_not_of(whitespace);
    if (start == std::string::npos) return "";
    const std::size_t end = s.find_last_not_of(whitespace);
    return s.substr(start, end - start + 1);
}

// Prompts for a full line of text and returns it trimmed
inline std::string readLine(const std::string& prompt) {
    std::cout << prompt;
    std::string line;
    std::getline(std::cin, line);
    return trim(line);
}

// Asks a yes/no question; anything other than y/Y counts as "no"
inline bool confirm(const std::string& prompt) {
    const std::string answer = readLine(prompt + " (y/N): ");
    return !answer.empty() && (answer[0] == 'y' || answer[0] == 'Y');
}

} // namespace input

#endif // End of INPUT_UTILS_H