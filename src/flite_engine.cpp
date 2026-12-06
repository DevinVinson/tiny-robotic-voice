#include "trv/speech_engine.h"

#include "trv/audio_processing.h"
#include "trv/text_normalizer.h"

extern "C" {
#include "cst_cg.h"
#include "cst_hrg.h"
#include "cst_track.h"
#include "cst_utt_utils.h"
#include "flite.h"

cst_voice* register_cmu_us_kal16(const char* voxdir);
void unregister_cmu_us_kal16(cst_voice* voice);
cst_voice* register_cmu_us_rms(const char* voxdir);
void unregister_cmu_us_rms(cst_voice* voice);
cst_voice* register_cmu_us_slt(const char* voxdir);
void unregister_cmu_us_slt(cst_voice* voice);
}

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace trv {
namespace {

constexpr double kPi = 3.14159265358979323846;

cst_uttfunc g_original_postlex = nullptr;
cst_uttfunc g_original_diphone_f0 = nullptr;

std::string lower_ascii(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (char c : text) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

bool is_function_word(std::string_view w) {
    return w == "the" || w == "a" || w == "an" || w == "to" || w == "of" || w == "in" ||
           w == "on" || w == "at" || w == "for" || w == "with" || w == "by" || w == "from" ||
           w == "as" || w == "is" || w == "are" || w == "was" || w == "were" || w == "be" ||
           w == "been" || w == "am" || w == "it" || w == "its" || w == "that" || w == "this" ||
           w == "these" || w == "those" || w == "and" || w == "or" || w == "if" || w == "so" ||
           w == "than" || w == "into" || w == "onto" || w == "has" || w == "have" || w == "had" ||
           w == "do" || w == "does" || w == "did" || w == "will" || w == "would" || w == "can" ||
           w == "could" || w == "should" || w == "we" || w == "you" || w == "i" || w == "he" ||
           w == "she" || w == "they" || w == "my" || w == "your" || w == "our" || w == "their";
}

bool is_emphasis_word(std::string_view w) {
    return w == "not" || w == "never" || w == "no" || w == "none" || w == "nothing" ||
           w == "only" || w == "just" || w == "but" || w == "however" || w == "actually" ||
           w == "really" || w == "very" || w == "always" || w == "don't" || w == "can't" ||
           w == "won't" || w == "isn't" || w == "aren't" || w == "didn't" || w == "failed" ||
           w == "error" || w == "done" || w == "ready" || w == "warning";
}

bool has_any_char(const char* text, const char* chars) {
    if (!text) return false;
    for (const char* p = text; *p != '\0'; ++p) {
        if (std::strchr(chars, *p) != nullptr) {
            return true;
        }
    }
    return false;
}

double smoothstep(double edge0, double edge1, double x) {
    if (edge1 <= edge0) return x >= edge1 ? 1.0 : 0.0;
    const double t = std::clamp((x - edge0) / (edge1 - edge0), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

double phrase_f0_multiplier(double u, double remaining_sec, BoundaryTone boundary,
                            bool is_yes_no_question, bool is_wh_question, double expression) {
    const double expr = std::clamp(expression, 0.0, 1.5);
    if (expr <= 1e-4) {
        return 1.0;
    }

    // Subtle natural breath arc: gentle onset energy followed by gradual declination.
    const double onset_lift = 0.032 * std::exp(-std::pow((u - 0.10) / 0.14, 2.0));
    double delta = 0.0;

    switch (boundary) {
        case BoundaryTone::Question: {
            if (is_wh_question) {
                // Wh-questions peak gently near the opening wh-word with a soft inquisitive tail.
                const double wh_focus = 0.065 * std::exp(-std::pow((u - 0.12) / 0.16, 2.0));
                const double body_decline = -0.045 * smoothstep(0.22, 0.82, u);
                const double tail_t =
                    remaining_sec < 0.17 ? smoothstep(0.17, 0.0, remaining_sec) : 0.0;
                const double tail_lift = 0.065 * tail_t * smoothstep(0.55, 0.85, u);
                delta = wh_focus + body_decline + tail_lift;
            } else if (is_yes_no_question) {
                // Yes/no questions glide smoothly upward across the final stressed phrase tail.
                const double mild_decline = -0.025 * smoothstep(0.10, 0.65, u);
                const double tail_window = 0.25;
                const double time_rise =
                    remaining_sec < tail_window ? smoothstep(tail_window, 0.0, remaining_sec) : 0.0;
                const double pos_rise = smoothstep(0.66, 1.0, u);
                const double rise = std::min(time_rise, pos_rise);
                delta = onset_lift + mild_decline + 0.18 * rise;
            }
            break;
        }
        case BoundaryTone::Continuation: {
            // Clause boundaries stay "open" with a gentle continuation lift at the end.
            const double gentle_decline = -0.032 * smoothstep(0.15, 0.78, u);
            const double tail_window = 0.18;
            const double time_rise =
                remaining_sec < tail_window ? smoothstep(tail_window, 0.0, remaining_sec) : 0.0;
            const double pos_rise = smoothstep(0.76, 1.0, u);
            const double cont_lift = 0.062 * std::min(time_rise, pos_rise);
            delta = onset_lift + gentle_decline + cont_lift;
            break;
        }
        case BoundaryTone::Exclamation: {
            // Exclamations carry a subtle bright mid-early peak and firm cadence.
            const double bright_peak = 0.060 * std::exp(-std::pow((u - 0.24) / 0.24, 2.0));
            const double finish_drop = -0.045 * smoothstep(0.60, 1.0, u);
            delta = bright_peak + finish_drop;
            break;
        }
        case BoundaryTone::Declarative: {
            // Declarative sentences gently rise on entry and fall cleanly to a finished cadence.
            const double declination = -0.062 * (0.5 - 0.5 * std::cos(kPi * u));
            const double final_fall = -0.030 * smoothstep(0.82, 1.0, u);
            delta = onset_lift + declination + final_fall;
            break;
        }
        case BoundaryTone::Neutral: {
            // Mid-stream fragments use a gentle arc without a hard declarative drop.
            const double mild_decline = -0.030 * (0.5 - 0.5 * std::cos(kPi * u));
            delta = onset_lift + mild_decline;
            break;
        }
    }

    return 1.0 + delta * expr;
}

cst_utterance* trv_postlex_hook(cst_utterance* u) {
    if (g_original_postlex) {
        u = (*g_original_postlex)(u);
    }
    if (!u) {
        return nullptr;
    }

    const double expression = get_param_float(u->features, "trv_expression", 1.0f);
    const double rhythm_scale = std::clamp(expression, 0.0, 1.35);
    if (rhythm_scale <= 1e-4) {
        return u;
    }

    cst_relation* token_rel = utt_relation(u, "Token");
    if (!token_rel) {
        return u;
    }

    std::vector<cst_item*> tokens;
    for (cst_item* tok = relation_head(token_rel); tok; tok = item_next(tok)) {
        tokens.push_back(tok);
    }
    if (tokens.empty()) {
        return u;
    }

    for (std::size_t idx = 0; idx < tokens.size(); ++idx) {
        cst_item* tok = tokens[idx];
        const char* raw_name = item_feat_string(tok, "name");
        const char* punc = item_feat_string(tok, "punc");
        const std::string word = lower_ascii(raw_name ? raw_name : "");

        double stretch = 1.0;
        if (is_function_word(word)) {
            stretch = 0.92;
        } else if (is_emphasis_word(word)) {
            stretch = 1.05;
        } else if (word.size() >= 7) {
            stretch = 1.02;
        }

        // Pre-boundary lengthening before clause and sentence breaks creates natural pacing.
        const bool is_last = (idx + 1 == tokens.size());
        if (is_last || has_any_char(punc, ".?!")) {
            stretch *= 1.11;
        } else if (has_any_char(punc, ",;:")) {
            stretch *= 1.07;
        }

        const double scaled_stretch = 1.0 + (stretch - 1.0) * rhythm_scale;
        item_set_float(tok, "local_duration_stretch", static_cast<float>(scaled_stretch));
    }

    return u;
}

cst_utterance* trv_cg_post_f0_hook(cst_utterance* u) {
    if (!u || !feat_present(u->features, "param_track")) {
        return u;
    }
    cst_track* param_track = val_track(utt_feat_val(u, "param_track"));
    cst_cg_db* cg_db = val_cg_db(utt_feat_val(u, "cg_db"));
    if (!param_track || !cg_db || param_track->num_frames <= 0) {
        return u;
    }

    const int n = param_track->num_frames;
    const double frame_step = cg_db->frame_advance > 0.0f ? cg_db->frame_advance : 0.005;
    const double expression = get_param_float(u->features, "trv_expression", 1.0f);
    const auto boundary =
        static_cast<BoundaryTone>(get_param_int(u->features, "trv_boundary_tone", 1));
    const bool is_yes_no = get_param_int(u->features, "trv_yes_no_question", 0) != 0;
    const bool is_wh = get_param_int(u->features, "trv_wh_question", 0) != 0;

    // 1. Two-pass zero-phase micro-smoothing over contiguous voiced F0 runs removes
    //    CART stair-stepping while keeping real syllable pitch contours crisp.
    std::vector<float> tmp(static_cast<std::size_t>(n), 0.0f);
    for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < n; ++i) {
            const float cur = param_track->frames[i][0];
            if (cur <= 0.0f) {
                tmp[static_cast<std::size_t>(i)] = 0.0f;
                continue;
            }
            const bool has_prev = (i > 0 && param_track->frames[i - 1][0] > 0.0f);
            const bool has_next = (i + 1 < n && param_track->frames[i + 1][0] > 0.0f);
            if (has_prev && has_next) {
                tmp[static_cast<std::size_t>(i)] =
                    0.2f * param_track->frames[i - 1][0] +
                    0.6f * cur +
                    0.2f * param_track->frames[i + 1][0];
            } else {
                tmp[static_cast<std::size_t>(i)] = cur;
            }
        }
        for (int i = 0; i < n; ++i) {
            param_track->frames[i][0] = tmp[static_cast<std::size_t>(i)];
        }
    }

    int v_start = -1;
    int v_end = -1;
    for (int i = 0; i < n; ++i) {
        if (param_track->frames[i][0] > 0.0f) {
            if (v_start < 0) v_start = i;
            v_end = i;
        }
    }
    if (v_start < 0 || v_end <= v_start) {
        return u;
    }

    // 2. Detect internal clause pauses (>= 75 ms unvoiced gap inside speech) so clauses
    //    before internal commas get a gentle continuation lift.
    std::vector<int> internal_pauses;
    int gap_start = -1;
    for (int i = v_start; i <= v_end; ++i) {
        if (param_track->frames[i][0] <= 0.0f) {
            if (gap_start < 0) gap_start = i;
        } else if (gap_start >= 0) {
            if (i - gap_start >= 15) {
                internal_pauses.push_back(gap_start);
            }
            gap_start = -1;
        }
    }

    const double span = static_cast<double>(v_end - v_start);
    const double expr = std::clamp(expression, 0.0, 1.5);
    const double base_mean =
        get_param_float(u->features, "int_f0_target_mean", cg_db->f0_mean) *
        get_param_float(u->features, "f0_shift", 1.0f);
    // Keep voiced tails warm and resonant (avoid dipping into creaky sub-bass on spamf0 voices).
    const float f0_floor = std::max(55.0f, static_cast<float>(base_mean * 0.72));
    // Voices with spamf0 already carry a trained phrase declination; blend gently on declarative endings.
    const double contour_expr =
        (cg_db->spamf0 && boundary == BoundaryTone::Declarative) ? (expr * 0.65) : expr;

    for (int i = v_start; i <= v_end; ++i) {
        float f0 = param_track->frames[i][0];
        if (f0 <= 0.0f) {
            continue;
        }
        const double pos = static_cast<double>(i - v_start) / span;
        const double remaining_sec = static_cast<double>(v_end - i) * frame_step;
        double mult =
            phrase_f0_multiplier(pos, remaining_sec, boundary, is_yes_no, is_wh, contour_expr);

        // Subtle continuation lift immediately before an internal clause pause.
        for (int pause_frame : internal_pauses) {
            const int dist = pause_frame - i;
            if (dist > 0 && dist <= 24) {  // up to 120 ms before pause
                const double t = smoothstep(24.0, 0.0, static_cast<double>(dist));
                mult += 0.042 * expr * t;
            }
        }

        const float shaped = std::clamp(static_cast<float>(f0 * mult), f0_floor, 650.0f);
        param_track->frames[i][0] = shaped;
    }

    return u;
}

cst_utterance* trv_diphone_f0_hook(cst_utterance* u) {
    if (g_original_diphone_f0) {
        u = (*g_original_diphone_f0)(u);
    }
    if (!u) {
        return nullptr;
    }

    cst_relation* targ_rel = utt_relation(u, "Target");
    if (!targ_rel) {
        return u;
    }

    std::vector<cst_item*> targets;
    for (cst_item* t = relation_head(targ_rel); t; t = item_next(t)) {
        targets.push_back(t);
    }
    if (targets.size() < 2) {
        return u;
    }

    const double expression = get_param_float(u->features, "trv_expression", 1.0f);
    const auto boundary =
        static_cast<BoundaryTone>(get_param_int(u->features, "trv_boundary_tone", 1));
    const bool is_yes_no = get_param_int(u->features, "trv_yes_no_question", 0) != 0;
    const bool is_wh = get_param_int(u->features, "trv_wh_question", 0) != 0;

    const double start_pos = item_feat_float(targets.front(), "pos");
    const double end_pos = item_feat_float(targets.back(), "pos");
    const double span = std::max(1e-3, end_pos - start_pos);

    for (cst_item* t : targets) {
        const double pos = item_feat_float(t, "pos");
        const double f0 = item_feat_float(t, "f0");
        const double u_norm = std::clamp((pos - start_pos) / span, 0.0, 1.0);
        const double remaining_sec = std::max(0.0, end_pos - pos);
        const double mult =
            phrase_f0_multiplier(u_norm, remaining_sec, boundary, is_yes_no, is_wh, expression);
        item_set_float(t, "f0", std::clamp(static_cast<float>(f0 * mult), 55.0f, 650.0f));
    }

    return u;
}

bool is_abbreviation_period(const std::string& text, std::size_t dot_index) {
    // Decimal numbers like 3.14 or v1.2
    if (dot_index > 0 && dot_index + 1 < text.size() &&
        std::isdigit(static_cast<unsigned char>(text[dot_index - 1])) &&
        std::isdigit(static_cast<unsigned char>(text[dot_index + 1]))) {
        return true;
    }
    // Extract the word immediately before the period.
    std::size_t start = dot_index;
    while (start > 0 &&
           (std::isalpha(static_cast<unsigned char>(text[start - 1])) || text[start - 1] == '.')) {
        --start;
    }
    const std::string token = lower_ascii(std::string_view(text.data() + start, dot_index - start));
    return token == "mr" || token == "mrs" || token == "ms" || token == "dr" || token == "prof" ||
           token == "sr" || token == "jr" || token == "st" || token == "vs" || token == "etc" ||
           token == "e.g" || token == "i.e" || token == "u.s" || token == "fig" ||
           token == "no" || token == "inc" || token == "ltd";
}

std::vector<std::string> split_into_sentences(const std::string& text) {
    std::vector<std::string> sentences;
    std::size_t start = 0;

    auto push_slice = [&](std::size_t end) {
        while (start < end && std::isspace(static_cast<unsigned char>(text[start]))) {
            ++start;
        }
        while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1]))) {
            --end;
        }
        if (end > start) {
            sentences.push_back(text.substr(start, end - start));
        }
    };

    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '\n') {
            push_slice(i);
            start = i + 1;
            continue;
        }
        if (c == '.' || c == '!' || c == '?') {
            // Skip runs like "..." or "?!"
            if (c == '.' && i + 1 < text.size() && text[i + 1] == '.') {
                continue;
            }
            if (c == '.' && is_abbreviation_period(text, i)) {
                continue;
            }
            std::size_t end = i + 1;
            while (end < text.size() &&
                   (text[end] == '"' || text[end] == '\'' || text[end] == ')' ||
                    text[end] == ']' || text[end] == '!' || text[end] == '?')) {
                ++end;
            }
            if (end == text.size() || std::isspace(static_cast<unsigned char>(text[end]))) {
                push_slice(end);
                start = end;
                i = end > 0 ? end - 1 : 0;
            }
        }
    }

    if (start < text.size()) {
        push_slice(text.size());
    }
    if (sentences.empty() && !text.empty()) {
        sentences.push_back(text);
    }
    return sentences;
}

struct VoiceProfile {
    double base_duration_stretch;
    double native_f0_stddev;
};

VoiceProfile profile_for(const std::string& model) {
    if (model == "slt") {
        return {0.98, 27.0};
    }
    if (model == "rms") {
        return {0.96, 24.0};
    }
    return {1.02, 11.5};  // kal16
}

class FliteEngine final : public SpeechEngine {
public:
    FliteEngine() {
        flite_init();
        try {
            kal16_voice_ = register_cmu_us_kal16(nullptr);
            if (!kal16_voice_) {
                throw std::runtime_error(
                    "The bundled cmu_us_kal16 voice could not be initialized.");
            }
            rms_voice_ = register_cmu_us_rms(nullptr);
            if (!rms_voice_) {
                throw std::runtime_error(
                    "The bundled cmu_us_rms voice could not be initialized.");
            }
            slt_voice_ = register_cmu_us_slt(nullptr);
            if (!slt_voice_) {
                throw std::runtime_error(
                    "The bundled cmu_us_slt voice could not be initialized.");
            }

            const int kal16_rate = feat_int(kal16_voice_->features, "sample_rate");
            const int rms_rate = feat_int(rms_voice_->features, "sample_rate");
            const int slt_rate = feat_int(slt_voice_->features, "sample_rate");
            if (kal16_rate <= 0 || rms_rate <= 0 || slt_rate <= 0) {
                throw std::runtime_error(
                    "A bundled voice reported an invalid sample rate.");
            }
            if (kal16_rate != rms_rate || kal16_rate != slt_rate) {
                throw std::runtime_error(
                    "Bundled voice sample rates do not match.");
            }
            sample_rate_ = kal16_rate;

            install_prosody_hooks();
        } catch (...) {
            unregister_voices();
            throw;
        }
    }

    ~FliteEngine() override { unregister_voices(); }

    int sample_rate() const override { return sample_rate_; }

    PcmAudio synthesize(const std::string& text,
                        const VoiceSettings& settings) override {
        cst_voice* voice = voice_for(settings.model);
        const VoiceProfile profile = profile_for(settings.model);

        flite_feat_set_float(
            voice->features, "duration_stretch",
            static_cast<float>(profile.base_duration_stretch / settings.speed));
        flite_feat_set_float(
            voice->features, "f0_shift",
            static_cast<float>(std::pow(2.0, settings.pitch_semitones / 12.0)));
        flite_feat_set_float(
            voice->features, "int_f0_target_stddev",
            static_cast<float>(profile.native_f0_stddev * settings.expression));
        flite_feat_set_float(
            voice->features, "trv_expression",
            static_cast<float>(settings.expression));

        PcmAudio combined;
        combined.sample_rate = sample_rate_;
        combined.channels = 1;

        const auto sentences = split_into_sentences(text);
        for (const auto& sentence : sentences) {
            NormalizedSpeech normalized = normalize_for_speech(sentence);
            const std::string& speakable =
                normalized.text.empty() ? sentence : normalized.text;
            if (speakable.empty()) {
                continue;
            }

            flite_feat_set_int(voice->features, "trv_boundary_tone",
                               static_cast<int>(normalized.boundary));
            flite_feat_set_int(voice->features, "trv_yes_no_question",
                               normalized.is_yes_no_question ? 1 : 0);
            flite_feat_set_int(voice->features, "trv_wh_question",
                               normalized.is_wh_question ? 1 : 0);

            cst_wave* wave = flite_text_to_wave(speakable.c_str(), voice);
            if (!wave) {
                throw std::runtime_error("Flite did not produce a waveform.");
            }

            PcmAudio segment;
            segment.sample_rate = wave->sample_rate;
            segment.channels = wave->num_channels;
            const std::size_t count = static_cast<std::size_t>(wave->num_samples) *
                                      static_cast<std::size_t>(wave->num_channels);
            segment.samples.assign(wave->samples, wave->samples + count);
            delete_wave(wave);

            if (!segment.samples.empty()) {
                shape_speech_audio(segment, settings, normalized.boundary);
                combined.sample_rate = segment.sample_rate;
                combined.channels = segment.channels;
                combined.samples.insert(combined.samples.end(),
                                        segment.samples.begin(), segment.samples.end());
            }
        }

        return combined;
    }

private:
    void install_prosody_hooks() {
        auto wrap_postlex = [](cst_voice* v) {
            const cst_val* existing = feat_val(v->features, "postlex_func");
            if (existing) {
                const cst_uttfunc fn = val_uttfunc(existing);
                if (fn != &trv_postlex_hook) {
                    g_original_postlex = fn;
                }
            }
            feat_set(v->features, "postlex_func", uttfunc_val(&trv_postlex_hook));
        };

        wrap_postlex(kal16_voice_);
        wrap_postlex(rms_voice_);
        wrap_postlex(slt_voice_);

        if (const cst_val* f0_val = feat_val(kal16_voice_->features, "f0_model_func")) {
            const cst_uttfunc fn = val_uttfunc(f0_val);
            if (fn != &trv_diphone_f0_hook) {
                g_original_diphone_f0 = fn;
            }
        }
        feat_set(kal16_voice_->features, "f0_model_func", uttfunc_val(&trv_diphone_f0_hook));

        feat_set(rms_voice_->features, "cg_post_f0_hook_func", uttfunc_val(&trv_cg_post_f0_hook));
        feat_set(slt_voice_->features, "cg_post_f0_hook_func", uttfunc_val(&trv_cg_post_f0_hook));
    }

    cst_voice* voice_for(const std::string& model) const {
        if (model == "slt") return slt_voice_;
        if (model == "rms") return rms_voice_;
        if (model == "kal16") return kal16_voice_;
        throw std::runtime_error("Unknown voice model: " + model + ".");
    }

    void unregister_voices() {
        if (slt_voice_) {
            unregister_cmu_us_slt(slt_voice_);
            slt_voice_ = nullptr;
        }
        if (rms_voice_) {
            unregister_cmu_us_rms(rms_voice_);
            rms_voice_ = nullptr;
        }
        if (kal16_voice_) {
            unregister_cmu_us_kal16(kal16_voice_);
            kal16_voice_ = nullptr;
        }
    }

    cst_voice* kal16_voice_ = nullptr;
    cst_voice* rms_voice_ = nullptr;
    cst_voice* slt_voice_ = nullptr;
    int sample_rate_ = 0;
};

}  // namespace

std::unique_ptr<SpeechEngine> make_flite_engine() {
    return std::make_unique<FliteEngine>();
}

}  // namespace trv
