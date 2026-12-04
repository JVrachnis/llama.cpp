#pragma once

#include "llama.h"

#include <string>
#include <vector>

// which Latin words of the prompt become known terms
enum common_script_guard_terms {
    COMMON_SCRIPT_GUARD_TERMS_NONE     = 0,
    COMMON_SCRIPT_GUARD_TERMS_EMBEDDED = 1, // words inside non-Latin text, and identifier-like words (upper case, digits, joined with . _ / : -)
    COMMON_SCRIPT_GUARD_TERMS_ALL      = 2,
};

struct common_script_guard_params {
    std::string allow;                 // comma separated scripts that may be generated, empty = all
    float       switch_penalty = 0.0f; // penalty for a Latin word that starts inside non-Latin text and is not a known term
    bool        base_always    = false; // false: detect non-Latin text from the generated words, true: always apply the penalty
    bool        ban_mixed      = true;  // ban a script switch inside a word
    int32_t     terms_prompt   = COMMON_SCRIPT_GUARD_TERMS_EMBEDDED;
    std::vector<std::string> terms;    // extra known terms

    bool active() const {
        return !allow.empty() || switch_penalty > 0.0f;
    }
};

// Sampler that restricts the scripts a model can write and discourages unmotivated switches to Latin script.
//
// - tokens with a character of a script that is not in `allow` are banned (punctuation, digits, symbols are always allowed)
// - a script switch inside a word is banned
// - a Latin word that starts inside non-Latin text gets `switch_penalty`, unless it is a known term:
//   a word of the prompt (see `terms_prompt`) or a word of `terms`
// - no penalty inside code spans, JSON blocks and tag-like special token pairs (tool calls, reasoning)
//
// Returns nullptr if a script name is not known.
struct llama_sampler * common_script_guard_init(const struct llama_vocab * vocab, const common_script_guard_params & params);

// prompt tokens (is_generated = false) feed the known terms, they do not change the detected language
void common_script_guard_accept(struct llama_sampler * smpl, llama_token token, bool is_generated);

// comma separated list of the script names accepted by `allow`
std::string common_script_guard_scripts();
