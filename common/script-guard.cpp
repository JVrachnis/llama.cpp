#include "script-guard.h"

#include "common.h"
#include "log.h"
#include "unicode.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

enum sg_script : uint8_t {
    SG_COMMON = 0, // punctuation, digits, symbols, marks
    SG_LATIN,
    SG_GREEK,
    SG_CYRILLIC,
    SG_ARMENIAN,
    SG_HEBREW,
    SG_ARABIC,
    SG_INDIC,
    SG_THAI,
    SG_GEORGIAN,
    SG_HANGUL,
    SG_KANA,
    SG_HAN,
    SG_OTHER,
    SG_COUNT,
};

static const char * const SG_NAMES[SG_COUNT] = {
    "common", "latin", "greek", "cyrillic", "armenian", "hebrew", "arabic", "indic", "thai", "georgian", "hangul", "kana", "han", "other",
};

struct sg_range {
    uint32_t  first;
    uint32_t  last;
    sg_script script;
    bool      letter;
};

// sorted, gaps are SG_OTHER letters
static const sg_range SG_RANGES[] = {
    { 0x0000,  0x0040,  SG_COMMON,   false },
    { 0x0041,  0x005A,  SG_LATIN,    true  },
    { 0x005B,  0x0060,  SG_COMMON,   false },
    { 0x0061,  0x007A,  SG_LATIN,    true  },
    { 0x007B,  0x00BF,  SG_COMMON,   false },
    { 0x00C0,  0x00D6,  SG_LATIN,    true  },
    { 0x00D7,  0x00D7,  SG_COMMON,   false },
    { 0x00D8,  0x00F6,  SG_LATIN,    true  },
    { 0x00F7,  0x00F7,  SG_COMMON,   false },
    { 0x00F8,  0x02AF,  SG_LATIN,    true  },
    { 0x02B0,  0x036F,  SG_COMMON,   false },
    { 0x0370,  0x0373,  SG_GREEK,    true  },
    { 0x0374,  0x0375,  SG_GREEK,    false },
    { 0x0376,  0x037D,  SG_GREEK,    true  },
    { 0x037E,  0x037E,  SG_GREEK,    false },
    { 0x037F,  0x0383,  SG_GREEK,    true  },
    { 0x0384,  0x0385,  SG_GREEK,    false },
    { 0x0386,  0x0386,  SG_GREEK,    true  },
    { 0x0387,  0x0387,  SG_GREEK,    false },
    { 0x0388,  0x03FF,  SG_GREEK,    true  },
    { 0x0400,  0x052F,  SG_CYRILLIC, true  },
    { 0x0530,  0x058F,  SG_ARMENIAN, true  },
    { 0x0590,  0x05FF,  SG_HEBREW,   true  },
    { 0x0600,  0x06FF,  SG_ARABIC,   true  },
    { 0x0750,  0x077F,  SG_ARABIC,   true  },
    { 0x08A0,  0x08FF,  SG_ARABIC,   true  },
    { 0x0900,  0x0DFF,  SG_INDIC,    true  },
    { 0x0E00,  0x0EFF,  SG_THAI,     true  },
    { 0x10A0,  0x10FF,  SG_GEORGIAN, true  },
    { 0x1100,  0x11FF,  SG_HANGUL,   true  },
    { 0x1C80,  0x1C8F,  SG_CYRILLIC, true  },
    { 0x1D00,  0x1DBF,  SG_LATIN,    true  },
    { 0x1DC0,  0x1DFF,  SG_COMMON,   false },
    { 0x1E00,  0x1EFF,  SG_LATIN,    true  },
    { 0x1F00,  0x1FFF,  SG_GREEK,    true  },
    { 0x2000,  0x2BFF,  SG_COMMON,   false },
    { 0x2C60,  0x2C7F,  SG_LATIN,    true  },
    { 0x2D00,  0x2D2F,  SG_GEORGIAN, true  },
    { 0x2DE0,  0x2DFF,  SG_CYRILLIC, true  },
    { 0x2E00,  0x2E7F,  SG_COMMON,   false },
    { 0x2E80,  0x303F,  SG_HAN,      false },
    { 0x3040,  0x30FF,  SG_KANA,     true  },
    { 0x3100,  0x312F,  SG_HAN,      true  },
    { 0x3130,  0x318F,  SG_HANGUL,   true  },
    { 0x3190,  0x31EF,  SG_HAN,      true  },
    { 0x31F0,  0x31FF,  SG_KANA,     true  },
    { 0x3200,  0x33FF,  SG_HAN,      false },
    { 0x3400,  0x9FFF,  SG_HAN,      true  },
    { 0xA640,  0xA69F,  SG_CYRILLIC, true  },
    { 0xA720,  0xA7FF,  SG_LATIN,    true  },
    { 0xA960,  0xA97F,  SG_HANGUL,   true  },
    { 0xAB30,  0xAB6F,  SG_LATIN,    true  },
    { 0xAC00,  0xD7FF,  SG_HANGUL,   true  },
    { 0xF900,  0xFAFF,  SG_HAN,      true  },
    { 0xFB00,  0xFB06,  SG_LATIN,    true  },
    { 0xFB13,  0xFB17,  SG_ARMENIAN, true  },
    { 0xFB1D,  0xFB4F,  SG_HEBREW,   true  },
    { 0xFB50,  0xFDFF,  SG_ARABIC,   true  },
    { 0xFE00,  0xFE0F,  SG_COMMON,   false },
    { 0xFE10,  0xFE1F,  SG_HAN,      false },
    { 0xFE20,  0xFE2F,  SG_COMMON,   false },
    { 0xFE30,  0xFE6F,  SG_HAN,      false },
    { 0xFE70,  0xFEFF,  SG_ARABIC,   true  },
    // fullwidth forms belong to CJK typography, also the fullwidth Latin letters
    { 0xFF00,  0xFFEF,  SG_HAN,      false },
    { 0xFFF0,  0xFFFF,  SG_COMMON,   false },
    { 0x1D000, 0x1D7FF, SG_COMMON,   false },
    { 0x1F000, 0x1FBFF, SG_COMMON,   false },
    { 0x20000, 0x3FFFF, SG_HAN,      true  },
    { 0xE0000, 0xE0FFF, SG_COMMON,   false },
};

static const size_t SG_N_RANGES = sizeof(SG_RANGES) / sizeof(SG_RANGES[0]);

static sg_range sg_lookup(uint32_t cpt) {
    size_t lo = 0;
    size_t hi = SG_N_RANGES;
    while (lo < hi) {
        const size_t mid = (lo + hi) / 2;
        if (cpt > SG_RANGES[mid].last) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    if (lo < SG_N_RANGES && cpt >= SG_RANGES[lo].first) {
        return SG_RANGES[lo];
    }
    return { cpt, cpt, SG_OTHER, true };
}

// true if some codepoint in [first, last] is of an allowed script
static bool sg_range_any_allowed(uint32_t first, uint32_t last, uint32_t mask) {
    if (mask & (1u << SG_OTHER)) {
        return true;
    }
    for (size_t i = 0; i < SG_N_RANGES; i++) {
        const auto & r = SG_RANGES[i];
        if (r.last >= first && r.first <= last && (mask & (1u << r.script))) {
            return true;
        }
    }
    return false;
}

enum sg_class : uint8_t {
    SG_C_NONE = 0, // nothing, or the token starts with a UTF-8 fragment
    SG_C_SPACE,
    SG_C_PUNCT,
    SG_C_JOIN,     // digits and the characters that join identifiers
    SG_C_LETTER,   // + script
};

static bool sg_is_join(uint32_t cpt) {
    return (cpt >= '0' && cpt <= '9') || cpt == '.' || cpt == '_' || cpt == '/' || cpt == ':' || cpt == '-' || cpt == '@' ||
            cpt == '#' || cpt == '=' || cpt == '&' || cpt == '?' || cpt == '%' || cpt == '+' || cpt == '~' || cpt == '\\';
}

static bool sg_is_space(uint32_t cpt) {
    return cpt == ' ' || cpt == '\n' || cpt == '\t' || cpt == '\r' || cpt == 0x00A0 || cpt == 0x3000;
}

static uint32_t sg_lower(uint32_t cpt) {
    if ((cpt >= 'A' && cpt <= 'Z') || (cpt >= 0x00C0 && cpt <= 0x00DE && cpt != 0x00D7)) {
        return cpt + 0x20;
    }
    return cpt;
}

static bool sg_is_upper(uint32_t cpt) {
    return (cpt >= 'A' && cpt <= 'Z') || (cpt >= 0x00C0 && cpt <= 0x00DE && cpt != 0x00D7);
}

struct sg_char {
    uint32_t cpt;
    uint8_t  cls;    // sg_class
    uint8_t  script; // script of a letter
};

// decodes the complete codepoints of `text`, returns the number of bytes used
// leading continuation bytes are skipped, `invalid` is set on any other malformed byte
static size_t sg_decode(const std::string & text, std::vector<sg_char> & out, bool & invalid) {
    size_t pos = 0;
    while (pos < text.size() && (static_cast<unsigned char>(text[pos]) & 0xC0) == 0x80) {
        pos++;
    }
    while (pos < text.size()) {
        const auto res = common_parse_utf8_codepoint(text, pos);
        if (res.status == utf8_parse_result::INCOMPLETE) {
            break;
        }
        if (res.status == utf8_parse_result::INVALID) {
            invalid = true;
            pos++;
            continue;
        }
        const auto r = sg_lookup(res.codepoint);
        sg_char c = { res.codepoint, SG_C_PUNCT, r.script };
        if (r.letter) {
            c.cls = SG_C_LETTER;
        } else if (sg_is_space(res.codepoint)) {
            c.cls = SG_C_SPACE;
        } else if (sg_is_join(res.codepoint)) {
            c.cls = SG_C_JOIN;
        }
        out.push_back(c);
        pos += res.bytes_consumed;
    }
    return pos;
}

static void sg_append_utf8(std::string & dst, uint32_t cpt) {
    dst += common_unicode_cpt_to_utf8(cpt);
}

static std::string sg_lower_word(const std::string & word) {
    std::vector<sg_char> chars;
    bool invalid = false;
    sg_decode(word, chars, invalid);
    std::string res;
    for (const auto & c : chars) {
        sg_append_utf8(res, sg_lower(c.cpt));
    }
    return res;
}

enum sg_flags : uint8_t {
    SG_F_SPECIAL = 1 << 0, // never changed
    SG_F_BANNED  = 1 << 1, // has a character of a script that is not allowed
    SG_F_MIXED   = 1 << 2, // has a script switch inside a word
    SG_F_CONTROL = 1 << 3,
    SG_F_OPEN    = 1 << 4, // special token that looks like <tag>
    SG_F_CLOSE   = 1 << 5, // special token that looks like </tag>
    SG_F_CONT    = 1 << 6, // starts with UTF-8 continuation bytes, checked against the pending sequence
};

enum sg_before : uint8_t {
    SG_B_LEAD = 0, // the Latin word starts with the token
    SG_B_SEP,      // after a space or punctuation inside the token
    SG_B_JOIN,     // after a joiner at the start of the token
};

enum sg_meta : uint8_t {
    SG_M_BEFORE = 3,
    SG_M_CLOSED = 1 << 2,
    SG_M_SHORT  = 1 << 3, // less than 2 letters, never penalized at a word start
};

// the first Latin word start of a token
struct sg_lat {
    std::string run;    // lower case letters
    bool        closed; // the word ends inside the token
    uint8_t     before;
};

struct sg_token {
    uint8_t flags      = 0;
    uint8_t first_cls  = SG_C_NONE;
    uint8_t first_scr  = SG_COMMON;
    int32_t lat        = -1;
};

// minimum length of a word part before a switch to another script is banned
static const int SG_MIX_MIN_NONLATIN = 2;
static const int SG_MIX_MIN_LATIN    = 4; // keeps cos, sin, log + Greek letter

static bool sg_mix_banned(uint8_t run_script, int run_len, uint8_t next_script) {
    if (run_script == next_script || run_len == 0) {
        return false;
    }
    return run_len >= (run_script == SG_LATIN ? SG_MIX_MIN_LATIN : SG_MIX_MIN_NONLATIN);
}

// per vocab and allow mask, shared by all samplers
struct sg_tables {
    std::vector<sg_token>                                 tokens;
    std::vector<std::string>                              pieces;
    std::vector<sg_lat>                                   lats;
    std::vector<llama_token>                              lat_tokens;          // token of each sg_lat
    std::vector<uint8_t>                                  lat_meta;            // before | SG_M_CLOSED | SG_M_SHORT of each sg_lat
    std::vector<llama_token>                              banned;              // SG_F_BANNED tokens
    std::vector<llama_token>                              mixed;               // SG_F_MIXED tokens
    std::vector<llama_token>                              conts;               // SG_F_CONT tokens
    std::vector<llama_token>                              first[SG_COUNT];     // tokens that start with a letter, by script
    std::unordered_map<std::string, std::vector<int32_t>> by_run; // run -> indexes into lats
};

static bool sg_fragment_allowed(const std::string & text, size_t pos, uint32_t mask) {
    // incomplete sequence at the end: allowed if a codepoint it can become is allowed,
    // the bytes that complete it are checked in sg_cont_allowed()
    const size_t n   = text.size() - pos;
    const size_t len = common_utf8_sequence_length(static_cast<unsigned char>(text[pos]));
    if (len < 2 || len > 4 || n >= len) {
        return false;
    }
    static const uint32_t lead_mask[5] = { 0, 0, 0x1F, 0x0F, 0x07 };
    uint32_t lo = static_cast<unsigned char>(text[pos]) & lead_mask[len];
    uint32_t hi = lo;
    for (size_t i = 1; i < len; i++) {
        if (i < n) {
            const uint32_t b = static_cast<unsigned char>(text[pos + i]) & 0x3F;
            lo = (lo << 6) | b;
            hi = (hi << 6) | b;
        } else {
            lo = (lo << 6);
            hi = (hi << 6) | 0x3F;
        }
    }
    return sg_range_any_allowed(lo, hi, mask);
}

// a token that starts with UTF-8 continuation bytes: allowed if it continues the pending sequence to an allowed codepoint
static bool sg_cont_allowed(const std::string & pending, const std::string & piece, uint32_t mask) {
    if (pending.empty()) {
        return false;
    }
    size_t n_cont = 0;
    while (n_cont < piece.size() && (static_cast<unsigned char>(piece[n_cont]) & 0xC0) == 0x80) {
        n_cont++;
    }
    const size_t len = common_utf8_sequence_length(static_cast<unsigned char>(pending[0]));
    if (len < 2 || len > 4 || pending.size() >= len || pending.size() + n_cont > len) {
        return false;
    }
    const std::string text = pending + piece.substr(0, n_cont);
    if (text.size() < len) {
        return n_cont == piece.size() && sg_fragment_allowed(text, 0, mask);
    }
    const auto res = common_parse_utf8_codepoint(text, 0);
    if (res.status != utf8_parse_result::SUCCESS) {
        return false;
    }
    return (mask & (1u << sg_lookup(res.codepoint).script)) != 0;
}

static std::shared_ptr<const sg_tables> sg_tables_build(const llama_vocab * vocab, uint32_t mask, bool ban_scripts) {
    auto res = std::make_shared<sg_tables>();
    const int32_t n_vocab = llama_vocab_n_tokens(vocab);
    res->tokens.resize(n_vocab);
    res->pieces.resize(n_vocab);

    std::vector<sg_char> chars;
    for (llama_token id = 0; id < n_vocab; id++) {
        auto & tok = res->tokens[id];
        const auto attr = llama_vocab_get_attr(vocab, id);
        const std::string piece = common_token_to_piece(vocab, id, true);
        res->pieces[id] = piece;

        if (attr & (LLAMA_TOKEN_ATTR_CONTROL | LLAMA_TOKEN_ATTR_USER_DEFINED | LLAMA_TOKEN_ATTR_UNKNOWN | LLAMA_TOKEN_ATTR_UNUSED)) {
            tok.flags |= SG_F_SPECIAL;
            // <tag> and </tag> tokens delimit structured output (tool calls, reasoning), other special tokens start a new turn
            const bool is_tag = piece.size() > 2 && piece[0] == '<' && piece.back() == '>' && piece[1] != '|';
            if (is_tag && piece[1] == '/') {
                tok.flags |= SG_F_CLOSE;
            } else if (is_tag) {
                tok.flags |= SG_F_OPEN;
            } else {
                tok.flags |= SG_F_CONTROL;
            }
            continue;
        }

        chars.clear();
        bool invalid = false;
        const size_t used = sg_decode(piece, chars, invalid);

        if (ban_scripts) {
            bool banned = invalid;
            for (const auto & c : chars) {
                if (!(mask & (1u << c.script))) {
                    banned = true;
                }
            }
            if (used < piece.size() && !sg_fragment_allowed(piece, used, mask)) {
                banned = true;
            }
            if (banned) {
                tok.flags |= SG_F_BANNED;
                res->banned.push_back(id);
                continue;
            }
            if (!piece.empty() && (static_cast<unsigned char>(piece[0]) & 0xC0) == 0x80) {
                tok.flags |= SG_F_CONT;
                res->conts.push_back(id);
            }
        }

        if (chars.empty()) {
            continue;
        }

        const bool starts_clean = (static_cast<unsigned char>(piece[0]) & 0xC0) != 0x80;
        if (starts_clean) {
            tok.first_cls = chars[0].cls;
            tok.first_scr = chars[0].script;
            if (tok.first_cls == SG_C_LETTER) {
                res->first[tok.first_scr].push_back(id);
            }
        }

        // script switch inside a word
        {
            uint8_t run_script = SG_COMMON;
            int     run_len    = 0;
            for (const auto & c : chars) {
                if (c.cls != SG_C_LETTER) {
                    run_len = 0;
                    continue;
                }
                if (run_len > 0 && c.script != run_script) {
                    if (sg_mix_banned(run_script, run_len, c.script)) {
                        tok.flags |= SG_F_MIXED;
                    }
                    run_len = 0;
                }
                run_script = c.script;
                run_len++;
            }
        }

        if (tok.flags & SG_F_MIXED) {
            res->mixed.push_back(id);
        }

        // first Latin word start
        for (size_t i = 0; i < chars.size(); i++) {
            if (chars[i].cls != SG_C_LETTER || chars[i].script != SG_LATIN) {
                continue;
            }
            if (i > 0 && chars[i - 1].cls == SG_C_LETTER) {
                continue;
            }
            if (i == 0 && !starts_clean) {
                break;
            }
            sg_lat lat;
            lat.before = SG_B_LEAD;
            if (i > 0) {
                // attached to the token start through joiners only
                bool joined = chars[i - 1].cls == SG_C_JOIN;
                for (size_t k = 0; k < i && joined; k++) {
                    joined = chars[k].cls == SG_C_JOIN;
                }
                lat.before = joined ? SG_B_JOIN : SG_B_SEP;
                if (!joined && chars[i - 1].cls == SG_C_JOIN) {
                    // joined to an earlier part of the same token, e.g. " wi-fi"
                    bool attached = false;
                    for (size_t k = i - 1; k-- > 0;) {
                        if (chars[k].cls == SG_C_JOIN) {
                            continue;
                        }
                        attached = chars[k].cls == SG_C_LETTER && chars[k].script == SG_LATIN;
                        break;
                    }
                    if (attached) {
                        continue;
                    }
                }
            }
            size_t j = i;
            while (j < chars.size() && chars[j].cls == SG_C_LETTER && chars[j].script == SG_LATIN) {
                sg_append_utf8(lat.run, sg_lower(chars[j].cpt));
                j++;
            }
            lat.closed = j < chars.size() || used < piece.size();
            tok.lat = (int32_t) res->lats.size();
            res->lat_tokens.push_back(id);
            res->lat_meta.push_back(lat.before | (lat.closed ? SG_M_CLOSED : 0) | (lat.run.size() < 2 ? SG_M_SHORT : 0));
            res->by_run[lat.run].push_back(tok.lat);
            res->lats.push_back(std::move(lat));
            break;
        }
    }
    return res;
}

static std::shared_ptr<const sg_tables> sg_tables_get(const llama_vocab * vocab, uint32_t mask, bool ban_scripts) {
    static std::mutex mtx;
    static std::map<std::pair<const llama_vocab *, uint64_t>, std::weak_ptr<const sg_tables>> cache;
    static std::vector<std::shared_ptr<const sg_tables>> keep; // most recent tables stay alive between requests

    const std::lock_guard<std::mutex> lock(mtx);
    const auto key = std::make_pair(vocab, ((uint64_t) mask << 1) | (ban_scripts ? 1 : 0));
    auto it = cache.find(key);
    if (it != cache.end()) {
        if (auto sp = it->second.lock()) {
            return sp;
        }
    }
    auto sp = sg_tables_build(vocab, mask, ban_scripts);
    cache[key] = sp;
    keep.push_back(sp);
    if (keep.size() > 4) {
        keep.erase(keep.begin());
    }
    return sp;
}

// known terms, copied on write
struct sg_terms {
    std::unordered_set<std::string> exact;
    std::unordered_set<std::string> prefixes;
    std::vector<uint8_t>            bits; // per sg_lat: 1 = run is a prefix of a term, 2 = run is a term
};

static const size_t SG_TERMS_MAX    = 20000;
static const size_t SG_TERM_LEN_MAX = 48;
static const float  SG_DECAY        = 0.95f;

struct sg_state {
    uint8_t     word_script = SG_COMMON;
    int32_t     word_len    = 0;
    bool        word_upper  = false;
    std::string word;                    // lower case Latin word in progress
    bool        prov        = false;     // the Latin word started inside non-Latin text
    bool        in_chunk    = false;     // no space since the last character
    bool        prev_join   = false;
    bool        chunk_latin = false;
    bool        chunk_ident = false;     // the chunk looks like an identifier
    bool        chunk_ctx   = false;     // the chunk started inside non-Latin text
    bool        join_after_alnum = false;
    std::vector<std::string> chunk_runs; // Latin words of the chunk (prompt only)
    float       n_nonlatin  = 0.0f;      // decayed word counts
    float       n_latin     = 0.0f;
    int32_t     region      = 0;         // depth of <tag> ... </tag> special tokens
    int32_t     code        = 0;         // 0, 1 = `code`, 3 = fenced block
    int32_t     ticks       = 0;
    int32_t     json_depth  = 0;
    bool        line_start  = true;
    int32_t     quote       = 0;         // inside quotation marks, quoted words do not count for the language
    bool        generated   = false;     // last accepted token was generated
    std::string pending;                 // incomplete UTF-8 sequence
};

struct common_script_guard_ctx {
    const llama_vocab *              vocab;
    common_script_guard_params       params;
    uint32_t                         mask;
    std::shared_ptr<const sg_tables> tables;
    std::shared_ptr<sg_terms>        terms;
    std::shared_ptr<sg_terms>        terms_init; // terms from params only
    sg_state                         st;
};

static void sg_terms_add(common_script_guard_ctx * ctx, const std::string & term) {
    if (term.size() < 2 || term.size() > SG_TERM_LEN_MAX) {
        return;
    }
    if (ctx->terms->exact.count(term) || ctx->terms->exact.size() >= SG_TERMS_MAX) {
        return;
    }
    if (ctx->terms.use_count() > 1) {
        ctx->terms = std::make_shared<sg_terms>(*ctx->terms);
    }
    auto & terms = *ctx->terms;
    terms.exact.insert(term);
    const auto & by_run = ctx->tables->by_run;
    for (size_t n = 1; n <= term.size(); n++) {
        if (n < term.size() && (static_cast<unsigned char>(term[n]) & 0xC0) == 0x80) {
            continue;
        }
        const std::string prefix = term.substr(0, n);
        terms.prefixes.insert(prefix);
        const auto it = by_run.find(prefix);
        if (it != by_run.end()) {
            for (const int32_t idx : it->second) {
                terms.bits[idx] |= (n == term.size()) ? 3 : 1;
            }
        }
    }
}

static bool sg_suspended(const sg_state & st) {
    return st.region > 0 || st.code > 0 || st.json_depth > 0;
}

static bool sg_ctx_nonlatin(const common_script_guard_ctx * ctx) {
    const auto & st = ctx->st;
    if (ctx->params.base_always) {
        return true;
    }
    const float n_nonlatin = st.n_nonlatin + (st.word_len > 0 && st.word_script != SG_LATIN ? 1.0f : 0.0f);
    return n_nonlatin >= 1.0f && n_nonlatin > st.n_latin;
}

static void sg_word_end(common_script_guard_ctx * ctx, bool is_generated) {
    auto & st = ctx->st;
    if (st.word_len == 0) {
        return;
    }
    const bool is_latin = st.word_script == SG_LATIN;
    if (is_latin && !is_generated && !st.word.empty()) {
        st.chunk_runs.push_back(st.word);
        if (st.word_upper) {
            st.chunk_ident = true;
        }
    }
    if (!sg_suspended(st) && st.quote == 0) {
        const bool known = is_latin && (st.word_len < 2 || ctx->terms->exact.count(st.word) > 0);
        if (!known) {
            st.n_nonlatin *= SG_DECAY;
            st.n_latin    *= SG_DECAY;
            (is_latin ? st.n_latin : st.n_nonlatin) += 1.0f;
        }
    }
    st.word_len   = 0;
    st.word_upper = false;
    st.word.clear();
    st.prov = false;
}

static void sg_chunk_end(common_script_guard_ctx * ctx, bool is_generated) {
    auto & st = ctx->st;
    if (!is_generated && !st.chunk_runs.empty()) {
        const int32_t mode = ctx->params.terms_prompt;
        if (mode == COMMON_SCRIPT_GUARD_TERMS_ALL || (mode == COMMON_SCRIPT_GUARD_TERMS_EMBEDDED && (st.chunk_ident || st.chunk_ctx))) {
            for (const auto & run : st.chunk_runs) {
                sg_terms_add(ctx, run);
            }
        }
    }
    st.chunk_runs.clear();
    st.in_chunk    = false;
    st.prev_join   = false;
    st.chunk_latin = false;
    st.chunk_ident = false;
    st.chunk_ctx   = false;
    st.join_after_alnum = false;
}

static void sg_ticks_end(sg_state & st) {
    if (st.ticks >= 3) {
        if (st.code != 1) {
            st.code = st.code == 3 ? 0 : 3;
        }
    } else if (st.ticks > 0) {
        if (st.code == 0) {
            st.code = 1;
        } else if (st.code == 1) {
            st.code = 0;
        }
    }
    st.ticks = 0;
}

static void sg_accept_char(common_script_guard_ctx * ctx, const sg_char & c, bool is_generated) {
    auto & st = ctx->st;

    if (c.cpt == '`') {
        st.ticks++;
    } else if (st.ticks > 0) {
        sg_ticks_end(st);
    }

    if (c.cls == SG_C_LETTER) {
        if (st.word_len > 0 && c.script != st.word_script) {
            sg_word_end(ctx, is_generated);
        }
        if (st.word_len == 0) {
            if (c.script == SG_LATIN && sg_ctx_nonlatin(ctx)) {
                st.chunk_ctx = true;
            }
            st.word_script = c.script;
            st.prov = c.script == SG_LATIN && is_generated && !sg_suspended(st) && sg_ctx_nonlatin(ctx) &&
                    !(st.prev_join && st.chunk_latin);
        }
        st.word_len++;
        if (c.script == SG_LATIN) {
            if (st.word.size() < SG_TERM_LEN_MAX) {
                sg_append_utf8(st.word, sg_lower(c.cpt));
            }
            st.word_upper = st.word_upper || sg_is_upper(c.cpt);
            st.chunk_latin = true;
        }
        if (st.join_after_alnum) {
            st.chunk_ident = true;
        }
        st.in_chunk   = true;
        st.prev_join  = false;
        st.line_start = false;
        return;
    }

    sg_word_end(ctx, is_generated);

    if (c.cls == SG_C_SPACE) {
        sg_chunk_end(ctx, is_generated);
        if (c.cpt == '\n') {
            st.line_start = true;
            st.quote      = 0;
            if (st.code == 1) {
                st.code = 0;
            }
        }
        return;
    }

    if (c.cls == SG_C_JOIN) {
        const bool is_digit = c.cpt >= '0' && c.cpt <= '9';
        if (is_digit && st.chunk_latin) {
            st.chunk_ident = true;
        }
        if (st.in_chunk && (st.chunk_latin || st.prev_join)) {
            st.join_after_alnum = st.chunk_latin;
        }
        st.prev_join = true;
    } else {
        st.prev_join = false;
        st.join_after_alnum = false;
        if (c.cpt == 0x00AB || c.cpt == 0x201C) {
            st.quote = 1;
        } else if (c.cpt == 0x00BB || c.cpt == 0x201D) {
            st.quote = 0;
        } else if (c.cpt == '"') {
            st.quote = st.quote ? 0 : 1;
        }
        if (c.cpt == '{' || c.cpt == '[') {
            if (st.json_depth > 0 || st.line_start) {
                st.json_depth++;
            }
        } else if ((c.cpt == '}' || c.cpt == ']') && st.json_depth > 0) {
            st.json_depth--;
        }
    }
    st.in_chunk   = true;
    st.line_start = false;
}

static void sg_state_reset(common_script_guard_ctx * ctx, bool is_generated) {
    sg_word_end(ctx, is_generated);
    sg_chunk_end(ctx, is_generated);
    ctx->st = sg_state();
    ctx->st.generated = is_generated;
}

void common_script_guard_accept(struct llama_sampler * smpl, llama_token token, bool is_generated) {
    if (!smpl) {
        return;
    }
    auto * ctx = (common_script_guard_ctx *) smpl->ctx;
    auto & st  = ctx->st;
    const auto & tables = *ctx->tables;
    if (token < 0 || token >= (llama_token) tables.tokens.size()) {
        return;
    }

    if (st.generated != is_generated) {
        st.n_nonlatin = 0.0f;
        st.n_latin    = 0.0f;
        st.generated  = is_generated;
    }

    const auto & tok = tables.tokens[token];
    if (tok.flags & SG_F_SPECIAL) {
        if (tok.flags & SG_F_CONTROL) {
            sg_state_reset(ctx, is_generated);
            return;
        }
        sg_word_end(ctx, is_generated);
        sg_chunk_end(ctx, is_generated);
        st.pending.clear();
        st.ticks      = 0;
        st.json_depth = 0;
        st.line_start = true;
        if (tok.flags & SG_F_OPEN) {
            st.region++;
        } else if ((tok.flags & SG_F_CLOSE) && st.region > 0) {
            st.region--;
        }
        return;
    }

    std::vector<sg_char> chars;
    bool invalid = false;
    const std::string text = st.pending + tables.pieces[token];
    const size_t used = sg_decode(text, chars, invalid);
    st.pending = text.substr(used);
    if (st.pending.size() > 4) {
        st.pending.clear();
    }
    for (const auto & c : chars) {
        sg_accept_char(ctx, c, is_generated);
    }
}

static const char * common_script_guard_name(const struct llama_sampler * /*smpl*/) {
    return "script-guard";
}

static void common_script_guard_accept_generated(struct llama_sampler * smpl, llama_token token) {
    common_script_guard_accept(smpl, token, true);
}

enum sg_lead_mode {
    SG_LEAD_FREE,  // a token that starts with Latin letters is not penalized
    SG_LEAD_START, // it starts a word
    SG_LEAD_CONT,  // it continues a Latin word that started inside non-Latin text
};

static sg_lead_mode sg_lead_mode_get(const sg_state & st) {
    if (st.word_len == 0) {
        return st.prev_join && st.chunk_latin ? SG_LEAD_FREE : SG_LEAD_START;
    }
    if (st.word_script != SG_LATIN) {
        // directly after a short non-Latin word part
        return SG_LEAD_START;
    }
    return st.prov ? SG_LEAD_CONT : SG_LEAD_FREE;
}

// true if the first Latin word start of a token is not a known term in the current state
static bool sg_lat_unknown(const common_script_guard_ctx * ctx, int32_t idx, sg_lead_mode lead_mode, std::string & word) {
    const auto &  st    = ctx->st;
    const auto &  terms = *ctx->terms;
    const uint8_t meta  = ctx->tables->lat_meta[idx];
    const bool known_start = (meta & SG_M_SHORT) || (terms.bits[idx] & ((meta & SG_M_CLOSED) ? 2 : 1));
    switch (meta & SG_M_BEFORE) {
        case SG_B_LEAD:
            if (lead_mode == SG_LEAD_START) {
                return !known_start;
            }
            if (lead_mode == SG_LEAD_CONT) {
                word.assign(st.word);
                word.append(ctx->tables->lats[idx].run);
                return (meta & SG_M_CLOSED) ? terms.exact.count(word) == 0 : terms.prefixes.count(word) == 0;
            }
            return false;
        case SG_B_SEP:
            return !known_start;
        case SG_B_JOIN:
            return !(st.in_chunk && st.chunk_latin) && !known_start;
    }
    return false;
}

static void common_script_guard_apply(struct llama_sampler * smpl, llama_token_data_array * cur_p) {
    auto * ctx = (common_script_guard_ctx *) smpl->ctx;
    const auto & st     = ctx->st;
    const auto & tables = *ctx->tables;

    const bool    suspended = sg_suspended(st);
    const bool    penalize  = !suspended && ctx->params.switch_penalty > 0.0f && sg_ctx_nonlatin(ctx);
    const bool    ban_mixed = !suspended && ctx->params.ban_mixed;
    const float   penalty   = ctx->params.switch_penalty;
    const int32_t n_tokens  = (int32_t) tables.tokens.size();

    std::string word;
    const sg_lead_mode lead_mode = sg_lead_mode_get(st);

    // candidates in token order: use the token lists
    const bool is_indexed = cur_p->size == (size_t) n_tokens && n_tokens > 0 &&
            cur_p->data[0].id == 0 && cur_p->data[n_tokens - 1].id == n_tokens - 1 && cur_p->data[n_tokens / 2].id == n_tokens / 2;
    if (is_indexed) {
        for (const llama_token id : tables.banned) {
            cur_p->data[id].logit = -INFINITY;
        }
        for (const llama_token id : tables.conts) {
            if (!sg_cont_allowed(st.pending, tables.pieces[id], ctx->mask)) {
                cur_p->data[id].logit = -INFINITY;
            }
        }
        if (ban_mixed) {
            for (const llama_token id : tables.mixed) {
                cur_p->data[id].logit = -INFINITY;
            }
            for (int script = 1; script < SG_COUNT; script++) {
                if (sg_mix_banned(st.word_script, st.word_len, (uint8_t) script)) {
                    for (const llama_token id : tables.first[script]) {
                        cur_p->data[id].logit = -INFINITY;
                    }
                }
            }
        }
        if (penalize) {
            const int32_t n_lats = (int32_t) tables.lats.size();
            for (int32_t idx = 0; idx < n_lats; idx++) {
                if (sg_lat_unknown(ctx, idx, lead_mode, word)) {
                    cur_p->data[tables.lat_tokens[idx]].logit -= penalty;
                }
            }
        }
        return;
    }

    for (size_t i = 0; i < cur_p->size; i++) {
        auto & cur = cur_p->data[i];
        if (cur.id < 0 || cur.id >= n_tokens) {
            continue;
        }
        const auto & tok = tables.tokens[cur.id];
        if (tok.flags & SG_F_SPECIAL) {
            continue;
        }
        if ((tok.flags & SG_F_BANNED) ||
            ((tok.flags & SG_F_CONT) && !sg_cont_allowed(st.pending, tables.pieces[cur.id], ctx->mask))) {
            cur.logit = -INFINITY;
            continue;
        }
        if (ban_mixed) {
            if ((tok.flags & SG_F_MIXED) ||
                (tok.first_cls == SG_C_LETTER && sg_mix_banned(st.word_script, st.word_len, tok.first_scr))) {
                cur.logit = -INFINITY;
                continue;
            }
        }
        if (penalize && tok.lat >= 0 && sg_lat_unknown(ctx, tok.lat, lead_mode, word)) {
            cur.logit -= penalty;
        }
    }
}

static void common_script_guard_reset(struct llama_sampler * smpl) {
    auto * ctx = (common_script_guard_ctx *) smpl->ctx;
    ctx->st    = sg_state();
    ctx->terms = ctx->terms_init;
}

static struct llama_sampler * common_script_guard_clone(const struct llama_sampler * smpl);

static void common_script_guard_free(struct llama_sampler * smpl) {
    delete (common_script_guard_ctx *) smpl->ctx;
}

static struct llama_sampler_i common_script_guard_i = {
    /* .name              = */ common_script_guard_name,
    /* .accept            = */ common_script_guard_accept_generated,
    /* .apply             = */ common_script_guard_apply,
    /* .reset             = */ common_script_guard_reset,
    /* .clone             = */ common_script_guard_clone,
    /* .free              = */ common_script_guard_free,
    /* .backend_init      = */ nullptr,
    /* .backend_accept    = */ nullptr,
    /* .backend_apply     = */ nullptr,
    /* .backend_set_input = */ nullptr,
    /* .backend_reset     = */ nullptr,
    /* .copy_state        = */ nullptr,
};

static struct llama_sampler * common_script_guard_clone(const struct llama_sampler * smpl) {
    const auto * ctx = (const common_script_guard_ctx *) smpl->ctx;
    return llama_sampler_init(&common_script_guard_i, new common_script_guard_ctx(*ctx));
}

std::string common_script_guard_scripts() {
    std::string res;
    for (int i = 1; i < SG_COUNT; i++) {
        res += (i > 1 ? "," : "");
        res += SG_NAMES[i];
    }
    return res;
}

struct llama_sampler * common_script_guard_init(const struct llama_vocab * vocab, const common_script_guard_params & params) {
    uint32_t mask = 1u << SG_COMMON;
    const bool ban_scripts = !params.allow.empty();
    if (ban_scripts) {
        for (const auto & name : string_split<std::string>(params.allow, ',')) {
            int script = -1;
            for (int i = 1; i < SG_COUNT; i++) {
                if (name == SG_NAMES[i]) {
                    script = i;
                }
            }
            if (script < 0) {
                LOG_ERR("%s: unknown script '%s', known: %s\n", __func__, name.c_str(), common_script_guard_scripts().c_str());
                return nullptr;
            }
            mask |= 1u << script;
        }
    } else {
        mask = ~0u;
    }

    auto * ctx = new common_script_guard_ctx {
        /* .vocab      = */ vocab,
        /* .params     = */ params,
        /* .mask       = */ mask,
        /* .tables     = */ sg_tables_get(vocab, mask, ban_scripts),
        /* .terms      = */ std::make_shared<sg_terms>(),
        /* .terms_init = */ nullptr,
        /* .st         = */ {},
    };
    ctx->terms->bits.assign(ctx->tables->lats.size(), 0);
    for (const auto & term : params.terms) {
        sg_terms_add(ctx, sg_lower_word(term));
    }
    ctx->terms_init = ctx->terms;

    return llama_sampler_init(&common_script_guard_i, ctx);
}
