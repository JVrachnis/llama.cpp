// usage: test-script-guard vocab.gguf < cases
// case line: allow|penalty|base|mode|terms|prompt|generated|candidate[,candidate...]
// prints the logit change of each candidate token sequence's first token after prompt+generated
#include "common.h"
#include "sampling.h"
#include "script-guard.h"
#include "llama.h"

#include <cmath>
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

static std::string unescape(std::string s) {
    size_t pos;
    while ((pos = s.find("\\n")) != std::string::npos) {
        s.replace(pos, 2, "\n");
    }
    while ((pos = s.find("[S]")) != std::string::npos) {
        s.replace(pos, 3, "<|im_start|>");
    }
    while ((pos = s.find("[E]")) != std::string::npos) {
        s.replace(pos, 3, "<|im_end|>");
    }
    return s;
}

int main(int argc, char ** argv) {
    if (argc < 2) {
        return 1;
    }
    llama_backend_init();
    auto mparams = llama_model_default_params();
    mparams.vocab_only = true;
    llama_model * model = llama_model_load_from_file(argv[1], mparams);
    if (!model) {
        return 1;
    }
    const llama_vocab * vocab = llama_model_get_vocab(model);
    const int n_vocab = llama_vocab_n_tokens(vocab);

    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        auto f = string_split<std::string>(line, '|');
        if (f.size() < 8) {
            continue;
        }
        common_script_guard_params p;
        p.allow          = f[0];
        p.switch_penalty = std::stof(f[1]);
        p.base_always    = f[2] == "always";
        p.terms_prompt   = f[3] == "all" ? 2 : f[3] == "none" ? 0 : 1;
        if (!f[4].empty()) {
            p.terms = string_split<std::string>(f[4], ',');
        }
        llama_sampler * smpl = common_script_guard_init(vocab, p);
        if (!smpl) {
            return 1;
        }
        for (auto t : common_tokenize(vocab, unescape(f[5]), false, true)) {
            common_script_guard_accept(smpl, t, false);
        }
        // "text~N" drops the last N tokens of the generated text, to stop inside a UTF-8 sequence
        size_t n_drop = 0;
        std::string gen = unescape(f[6]);
        const size_t tilde = gen.rfind('~');
        if (tilde != std::string::npos && tilde + 2 == gen.size() && gen.back() >= '1' && gen.back() <= '9') {
            n_drop = gen.back() - '0';
            gen.resize(tilde);
        }
        auto gen_toks = common_tokenize(vocab, gen, false, true);
        gen_toks.resize(gen_toks.size() > n_drop ? gen_toks.size() - n_drop : 0);
        for (auto t : gen_toks) {
            common_script_guard_accept(smpl, t, true);
        }
        std::vector<llama_token_data> cur(n_vocab);
        for (int i = 0; i < n_vocab; i++) {
            cur[i] = { i, 0.0f, 0.0f };
        }
        llama_token_data_array arr = { cur.data(), cur.size(), -1, false };
        const int64_t t0 = ggml_time_us();
        llama_sampler_apply(smpl, &arr);
        const int64_t t1 = ggml_time_us();
        int n_ban = 0;
        int n_pen = 0;
        for (int i = 0; i < n_vocab; i++) {
            n_ban += cur[i].logit == -INFINITY;
            n_pen += cur[i].logit < 0.0f && cur[i].logit != -INFINITY;
        }
        printf("[%s] + [%s]  (ban %d, pen %d, %.2f ms)\n", f[5].c_str(), f[6].c_str(), n_ban, n_pen, (t1 - t0) / 1000.0);
        for (const auto & cand : string_split<std::string>(f[7], ',')) {
            // "#ID" is a raw token id
            std::vector<llama_token> toks;
            const size_t hash = cand.find('#');
            if (hash != std::string::npos && hash + 1 < cand.size() && isdigit((unsigned char) cand[hash + 1])) {
                toks.push_back(std::stoi(cand.substr(hash + 1)));
            } else {
                toks = common_tokenize(vocab, unescape(cand), false, true);
            }
            if (toks.empty() || toks[0] < 0 || toks[0] >= n_vocab) {
                continue;
            }
            printf("    %-14s tok0='%s' -> %g\n", ("'" + cand + "'").c_str(), common_token_to_piece(vocab, toks[0], true).c_str(), cur[toks[0]].logit);
        }
        llama_sampler_free(smpl);
    }
    llama_model_free(model);
    return 0;
}
