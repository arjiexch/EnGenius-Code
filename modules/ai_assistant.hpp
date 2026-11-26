#ifndef AI_ASSISTANT_H // Prevents multiple inclusion of ai_assistant.hpp
#define AI_ASSISTANT_H // Marks AI_ASSISTANT_H as defined

#include <string> // Provides std::string for optional model configuration

// AI INTEGRATION (RULE-BASED + LOCAL OLLAMA ASSISTANT):
// Answers engineering & study formula/concept prompts using a local Ollama model
// when available (http://localhost:11434/api/chat via curl) and falls back to
// built-in offline formula/study rules when offline or if Ollama is inactive.
void runFormulaAssistantModule(const std::string& model = "llama3.2");

#endif // End of AI_ASSISTANT_H