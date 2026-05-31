#include "DataManager.h"
#include <algorithm>
#include <cctype>
#include <regex>
#include <sstream>
#include <iostream>
#include <optional>
#include <array>
#include <vector>
#include <unordered_map>

namespace Statix {

    // =========================================================================
    // GetField — case-insensitive, whitespace-trimmed column lookup.
    // Works on any Row regardless of internal key ordering.
    // =========================================================================

    static const std::vector<std::string> kDemographicKeywords = {
        // ... existing entries ...
        "email",
        "e-mail",
        "what do you mainly",   // "What do you mainly use your phone for?"
        "which time",           // "Which time do you use your phone the most?"
        "in your opinion",      // open-ended opinion
        "main reason",          // categorical, not ordinal
        "reason for",
    };
    // =========================================================================
   // Normalise
   // =========================================================================
    static std::string NormaliseKey(const std::string& s)
    {
        std::string out = s;
        // en-dash
        const std::string enDash = "\xE2\x80\x93";
        size_t pos = 0;
        while ((pos = out.find(enDash, pos)) != std::string::npos) {
            out.replace(pos, enDash.length(), "-"); ++pos;
        }
        // curly apostrophe
        const std::string curlyApos = "\xE2\x80\x99";
        pos = 0;
        while ((pos = out.find(curlyApos, pos)) != std::string::npos) {
            out.replace(pos, curlyApos.length(), "'"); ++pos;
        }
        // lowercase
        std::transform(out.begin(), out.end(), out.begin(), ::tolower);
        // trim
        out.erase(0, out.find_first_not_of(" \t\n\r"));
        auto e = out.find_last_not_of(" \t\n\r");
        if (e != std::string::npos) out.erase(e + 1);
        return out;
    }

    static std::string GetField(const Row& row, const std::string& colName)
    {
        std::string normTarget = NormaliseKey(colName);

        for (const auto& [key, val] : row)
        {
            if (NormaliseKey(key) == normTarget)
            {
                std::string v = val;
                size_t s = v.find_first_not_of(" \t\n\r");
                size_t en = v.find_last_not_of(" \t\n\r");
                return (s == std::string::npos) ? "" : v.substr(s, en - s + 1);
            }
        }
        return "";
    }
    // =========================================================================
    // DetectSociologyMode
    // =========================================================================
    bool DataManager::DetectSociologyMode(const Row& headerRow)
    {
        std::cout << "[DetectSociology] Header columns: ";
        for (const auto& [col, _] : headerRow)
            std::cout << "'" << col << "' ";
        std::cout << "\n";

        static const std::array<const char*, 15> kRequired = {
            "q7","q8","q9","q10","q11","q12","q13","q14",
            "q15","q16","q17r","q18","q19","q20","q21"
        };

        std::unordered_map<std::string, bool> found;
        for (const auto& [col, _] : headerRow)
        {
            std::string norm = col;
            std::transform(norm.begin(), norm.end(), norm.begin(), ::tolower);
            norm.erase(0, norm.find_first_not_of(" \t\n\r"));
            auto last = norm.find_last_not_of(" \t\n\r");
            if (last != std::string::npos) norm.erase(last + 1);
            found[norm] = true;
        }

        for (const char* req : kRequired)
            if (!found.count(req)) return false;

        static const std::array<const char*, 6> kExcludes = {
            "q1","q2","q3","q4","q5","q6"
        };
        for (const char* excl : kExcludes)
            if (found.count(excl)) return false;

        return true;
    }

    // =========================================================================
// DetectLikertColumns — Improved for real messy survey data
// =========================================================================
    std::vector<std::string> DataManager::DetectLikertColumns(const Row& headerRow)
    {
        std::vector<std::string> result;

        // Columns that are ALWAYS demographic — matched by exact full string only,
        // or very short/unambiguous substrings that cannot appear in a question.
        static const std::vector<std::string> kDemographicExact = {
            "timestamp", "date", "submitted",
            "name", "first name", "last name", "full name",
            "age", "gender", "sex",
            "email", "email address",
            "country", "city", "location", "region", "address",
            "education", "degree", "qualification",
            "field of study", "major", "subject", "discipline",
            "department", "division", "team", "unit",
            "employment type", "job type", "contract type",
            "job title", "position", "role", "designation",
            "company", "organisation", "organization", "employer",
            "industry", "sector",
            "id", "respondent", "participant",
            "nationality", "ethnicity", "race",
            "marital status", "relationship status",
            "income", "salary range",
            "language", "mother tongue",
            // Categorical free-text columns in this specific survey
            "what do you mainly use your phone for",
            "which time do you use your phone the most",
            "what is the main reason for mobile addiction",
            "in your opinion, what is the main reason"
        };

        // These signal a RESPONSE column — presence anywhere in header = Likert
        static const std::vector<std::string> kResponseSignals = {
            "how often", "how much", "how likely", "how satisfied",
            "how important", "how confident", "how well", "how effective",
            "to what extent",
            "do you feel", "do you use", "do you think", "do you stay",
            "do you lose", "does", "did you", "have you",
            "would you", "are you", "were you", "will you",
            "has your", "has the",
            "agree", "disagree", "satisfied", "satisfaction",
            "confident", "confidence", "comfortable",
            "likely", "likelihood", "recommend", "rate", "rating",
            "stress", "stressed", "anxiety", "wellbeing", "wellness",
            "support", "supported", "recognize", "recognised",
            "productive", "productivity", "effective", "effectiveness",
            "useful", "usability", "understand", "understanding",
            "probability", "chance", "view", "belief",
            "prefer", "preference",
            "important", "importance", "value", "impact",
            "trust", "motivation", "engagement", "commitment",
            "aware", "awareness",
            "difficult", "easy", "clear", "fair",
            "improve", "improvement",
            "restless", "uncomfortable", "anxious", "addicted", "addiction",
            "affect", "affects", "affected",
            "track of time", "face-to-face", "interaction",
            "sleep", "battery", "screen time", "social media"
        };

        auto trim = [](const std::string& s) -> std::string {
            std::string t = s;
            t.erase(0, t.find_first_not_of(" \t\n\r"));
            auto e = t.find_last_not_of(" \t\n\r");
            if (e != std::string::npos) t.erase(e + 1);
            return t;
            };

        auto toLower = [](const std::string& s) -> std::string {
            std::string t = s;
            std::transform(t.begin(), t.end(), t.begin(), ::tolower);
            return t;
            };

        // Unicode normalization for comparison
        auto normalizeUnicode = [](const std::string& s) -> std::string {
            std::string out = s;
            // en-dash → hyphen
            const std::string enDash = "\xE2\x80\x93";
            size_t pos = 0;
            while ((pos = out.find(enDash, pos)) != std::string::npos) {
                out.replace(pos, enDash.length(), "-"); ++pos;
            }
            // curly apostrophe → straight
            const std::string curlyApos = "\xE2\x80\x99";
            pos = 0;
            while ((pos = out.find(curlyApos, pos)) != std::string::npos) {
                out.replace(pos, curlyApos.length(), "'"); ++pos;
            }
            return out;
            };

        for (const auto& [col, _] : headerRow)
        {
            std::string trimmed = trim(col);
            if (trimmed.empty()) continue;
            std::string lower = toLower(normalizeUnicode(trimmed));

            bool isLikert = false;

            // ── 1. Explicit Q-number naming (Q1, Q7, Item3, Scale2…) ─────────
            if (std::regex_search(trimmed, std::regex(R"(^Q\d+)", std::regex::icase)) ||
                std::regex_search(trimmed, std::regex(R"(^Item\s*\d+)", std::regex::icase)) ||
                std::regex_search(trimmed, std::regex(R"(^Scale\s*\d+)", std::regex::icase)) ||
                std::regex_search(trimmed, std::regex(R"(^(Rating|Likert|Response|Score)\b)",
                    std::regex::icase)))
            {
                isLikert = true;
            }

            // ── 2. Pure number / fraction ─────────────────────────────────────
            else if (std::regex_match(lower, std::regex(R"(\s*\d+\s*(/\s*\d+)?\s*)")))
            {
                isLikert = true;
            }

            // ── 3. Check demographic EXACT list ──────────────────────────────
            // Only blacklist if the FULL column name matches (or is a prefix of)
            // a known demographic label — NOT by substring anymore.
            else
            {
                bool isDemographic = false;
                for (const auto& kw : kDemographicExact)
                {
                    // Exact match OR the column IS the keyword
                    if (lower == kw)
                    {
                        isDemographic = true;
                        break;
                    }
                    // Short keywords (≤12 chars) allowed as prefix/full match only
                    // Long keywords match as substring (they're full question texts)
                    if (kw.length() > 12 && lower.find(kw) != std::string::npos)
                    {
                        isDemographic = true;
                        break;
                    }
                }

                if (!isDemographic)
                {
                    // ── 4. Response-signal keywords ───────────────────────────
                    for (const auto& sig : kResponseSignals)
                    {
                        if (lower.find(sig) != std::string::npos)
                        {
                            isLikert = true;
                            break;
                        }
                    }

                    // ── 5. Long sentence heuristic ────────────────────────────
                    if (!isLikert && trimmed.length() > 30 &&
                        lower.find(' ') != std::string::npos)
                    {
                        isLikert = true;
                    }
                }
            }

            if (isLikert)
                result.push_back(trimmed);
        }

        return result;
    }
    static float MapMontyHallAnswer(const std::string& colLower, const std::string& valLower)
    {
        // Column: confidence level
        if (colLower.find("confident") != std::string::npos) {
            if (valLower.find("very confident") != std::string::npos) return 4.f;
            if (valLower.find("somewhat confident") != std::string::npos) return 3.f;
            if (valLower.find("neutral") != std::string::npos) return 2.f;
            if (valLower.find("not very") != std::string::npos) return 1.f;
            return 0.f;
        }
        // Column: heard of Monty Hall before
        if (colLower.find("heard") != std::string::npos) {
            if (valLower == "yes")   return 1.f;
            if (valLower == "no")    return 0.f;
            return 0.f;
        }
        // Column: what would you do (door choice)
        if (colLower.find("what would you do") != std::string::npos ||
            colLower.find("situation") != std::string::npos) {
            if (valLower.find("switch") != std::string::npos) return 2.f;
            if (valLower.find("stay") != std::string::npos) return 1.f;
            if (valLower.find("unsure") != std::string::npos) return 0.f;
            return 0.f;
        }
        // Column: why did you make that choice (reasoning)
        if (colLower.find("why did you") != std::string::npos ||
            colLower.find("reasoning") != std::string::npos) {
            if (valLower.find("probability") != std::string::npos) return 3.f;
            if (valLower.find("intuition") != std::string::npos) return 2.f;
            if (valLower.find("random") != std::string::npos) return 1.f;
            return 0.f;
        }
        // Column: probability of winning (initial, before reveal) — "1/2", "1/3", "2/3"
        if (colLower.find("probability of win") != std::string::npos &&
            colLower.find("initial") != std::string::npos) {
            if (valLower.find("1/3") != std::string::npos) return 1.f;
            if (valLower.find("1/2") != std::string::npos) return 2.f;
            if (valLower.find("2/3") != std::string::npos) return 3.f;
            return 0.f;
        }
        // Column: probability of winning if switching (after reveal)
        if (colLower.find("probability of win") != std::string::npos ||
            colLower.find("switching") != std::string::npos) {
            if (valLower.find("1/3") != std::string::npos) return 1.f;
            if (valLower.find("1/2") != std::string::npos) return 2.f;
            if (valLower.find("2/3") != std::string::npos) return 3.f;  // correct answer
            if (valLower.find("not sure") != std::string::npos) return 0.f;
            return 0.f;
        }
        // Column: change mind / probability-based reasoning
        if (colLower.find("reasoning") != std::string::npos ||
            colLower.find("change") != std::string::npos ||
            colLower.find("think prob") != std::string::npos) {
            if (valLower.find("yes") != std::string::npos) return 1.f;
            if (valLower.find("no") != std::string::npos) return 0.f;
            if (valLower.find("maybe") != std::string::npos) return 0.5f;
            return 0.f;
        }
        // Column: agree/disagree (Likert opinion)
        if (colLower.find("agree") != std::string::npos ||
            colLower.find("opinion") != std::string::npos) {
            if (valLower.find("strongly agree") != std::string::npos) return 5.f;
            if (valLower.find("agree") != std::string::npos) return 4.f;
            if (valLower.find("neutral") != std::string::npos) return 3.f;
            if (valLower.find("strongly disagree") != std::string::npos) return 1.f;
            if (valLower.find("disagree") != std::string::npos) return 2.f;
            return 0.f;
        }
        return 0.f;
    }
    std::string DataManager::Normalise(const std::string& s)
    {
        std::string out = s;
        // en-dash
        const std::string enDash = "\xE2\x80\x93";
        size_t pos = 0;
        while ((pos = out.find(enDash, pos)) != std::string::npos) {
            out.replace(pos, enDash.length(), "-"); ++pos;
        }
        // curly apostrophe → straight
        const std::string curlyApos = "\xE2\x80\x99";
        pos = 0;
        while ((pos = out.find(curlyApos, pos)) != std::string::npos) {
            out.replace(pos, curlyApos.length(), "'"); ++pos;
        }
        // trim
        while (!out.empty() && std::isspace((unsigned char)out.front())) out.erase(out.begin());
        while (!out.empty() && std::isspace((unsigned char)out.back()))  out.pop_back();
        return out;
    }
    static float UniversalTextToScore(const std::string& raw)
    {
        // Step 1: normalize unicode punctuation
        std::string temp = raw;
        const std::string enDash = "\xE2\x80\x93";
        const std::string curlyApos = "\xE2\x80\x99";
        size_t pos = 0;
        while ((pos = temp.find(enDash, pos)) != std::string::npos) { temp.replace(pos, enDash.length(), "-");  ++pos; }
        pos = 0;
        while ((pos = temp.find(curlyApos, pos)) != std::string::npos) { temp.replace(pos, curlyApos.length(), "'"); ++pos; }

        // Step 2: lowercase + trim
        std::string v = temp;
        std::transform(v.begin(), v.end(), v.begin(), ::tolower);
        v.erase(0, v.find_first_not_of(" \t\n\r"));
        auto e = v.find_last_not_of(" \t\n\r");
        if (e != std::string::npos) v.erase(e + 1);
        if (v.empty()) return -1.f;

        // ── Hours ranges (must come before stof — "7-8 hours" would parse as 7) ──
        if (v.find("less than 2") != std::string::npos) return 1.f;
        if (v.find("less than 5") != std::string::npos) return 1.f;
        if (v.find("more than 8") != std::string::npos) return 4.f;
        if (v.find("more than 6") != std::string::npos) return 4.f;
        if (v.find("7") != std::string::npos && v.find("8") != std::string::npos && v.find("hour") != std::string::npos) return 3.f;
        if (v.find("5") != std::string::npos && v.find("6") != std::string::npos && v.find("hour") != std::string::npos) return 2.f;
        if (v.find("4") != std::string::npos && v.find("6") != std::string::npos && v.find("hour") != std::string::npos) return 3.f;
        if (v.find("2") != std::string::npos && v.find("4") != std::string::npos && v.find("hour") != std::string::npos) return 2.f;

        // ── Yes qualified forms ──────────────────────────────────────────
        if (v.find("yes, a lot") != std::string::npos) return 3.f;
        if (v.find("yes, a little") != std::string::npos) return 2.f;
        if (v.find("not at all") != std::string::npos) return 0.f;
        if (v.find("not rarely") != std::string::npos) return 3.f;

        // ── Direct numeric ───────────────────────────────────────────────
        try { return static_cast<float>(std::stof(v)); }
        catch (...) {}

        // ── Fractions ────────────────────────────────────────────────────
        {
            std::smatch m;
            if (std::regex_match(v, m, std::regex(R"((\d+)\s*/\s*(\d+))"))) {
                float num = std::stof(m[1]), den = std::stof(m[2]);
                if (den != 0.f) return num / den;
            }
        }

        // ── Agree / disagree ("disagree" BEFORE "agree" — "disagree" contains "agree") ──
        if (v.find("strongly agree") != std::string::npos) return 5.f;
        if (v.find("strongly disagree") != std::string::npos) return 1.f;
        if (v.find("disagree") != std::string::npos) return 2.f;
        if (v.find("agree") != std::string::npos) return 4.f;
        if (v == "neutral" || v == "neither")                  return 3.f;
        if (v.find("neutral") != std::string::npos) return 3.f;

        // ── Satisfaction ("dissatisfied" BEFORE "satisfied") ─────────────
        if (v.find("very satisfied") != std::string::npos) return 5.f;
        if (v.find("very dissatisfied") != std::string::npos) return 1.f;
        if (v.find("dissatisfied") != std::string::npos) return 2.f;
        if (v.find("unsatisfied") != std::string::npos) return 2.f;
        if (v.find("satisfied") != std::string::npos) return 4.f;

        // ── Frequency ────────────────────────────────────────────────────
        if (v.find("almost every day") != std::string::npos) return 5.f;
        if (v.find("very often") != std::string::npos) return 5.f;
        if (v.find("always") != std::string::npos) return 5.f;
        if (v.find("few times a week") != std::string::npos) return 4.f;
        if (v.find("often") != std::string::npos) return 4.f;
        if (v.find("sometimes") != std::string::npos) return 3.f;
        if (v.find("occasionally") != std::string::npos) return 3.f;
        if (v.find("rarely") != std::string::npos) return 2.f;
        if (v.find("never") != std::string::npos) return 1.f;

        // ── Confidence ───────────────────────────────────────────────────
        if (v.find("very confident") != std::string::npos) return 5.f;
        if (v.find("somewhat confident") != std::string::npos) return 4.f;
        if (v.find("not very confident") != std::string::npos) return 2.f;
        if (v.find("not confident") != std::string::npos) return 1.f;
        if (v.find("confident") != std::string::npos) return 3.f;

        // ── Likelihood ───────────────────────────────────────────────────
        if (v.find("very likely") != std::string::npos) return 5.f;
        if (v.find("very unlikely") != std::string::npos) return 1.f;
        if (v.find("likely") != std::string::npos) return 4.f;
        if (v.find("unlikely") != std::string::npos) return 2.f;

        // ── Quality ──────────────────────────────────────────────────────
        if (v.find("excellent") != std::string::npos) return 5.f;
        if (v.find("very good") != std::string::npos) return 4.f;
        if (v.find("very poor") != std::string::npos) return 1.f;
        if (v.find("good") != std::string::npos) return 4.f;
        if (v.find("fair") != std::string::npos) return 3.f;
        if (v.find("poor") != std::string::npos) return 2.f;

        // ── Importance ───────────────────────────────────────────────────
        if (v.find("very important") != std::string::npos) return 5.f;
        if (v.find("not important") != std::string::npos) return 2.f;
        if (v.find("unimportant") != std::string::npos) return 1.f;
        if (v.find("important") != std::string::npos) return 4.f;

        // ── Mood / effect ────────────────────────────────────────────────
        if (v.find("positively") != std::string::npos) return 2.f;
        if (v.find("negatively") != std::string::npos) return 0.f;
        if (v.find("no effect") != std::string::npos) return 1.f;

        // ── Time of day ──────────────────────────────────────────────────
        if (v.find("late night") != std::string::npos) return 4.f;
        if (v.find("night") != std::string::npos) return 4.f;
        if (v.find("evening") != std::string::npos) return 3.f;
        if (v.find("afternoon") != std::string::npos) return 2.f;
        if (v.find("morning") != std::string::npos) return 1.f;

        // ── Yes / No / Maybe ─────────────────────────────────────────────
        if (v == "yes" || v == "yes.") return 1.f;
        if (v == "no" || v == "no.")  return 0.f;
        if (v.find("not sure") != std::string::npos) return 0.5f;
        if (v.find("maybe") != std::string::npos) return 0.5f;
        if (v.find("unsure") != std::string::npos) return 0.5f;

        // ── Ordinal magnitude ────────────────────────────────────────────
        if (v == "none" || v == "not at all") return 0.f;
        if (v == "low" || v == "a little")  return 1.f;
        if (v == "medium" || v == "moderate") return 3.f;
        if (v == "high" || v == "a lot")    return 4.f;
        if (v == "very high")                 return 5.f;

        // ── Door / choice ────────────────────────────────────────────────
        if (v.find("switch") != std::string::npos) return 2.f;
        if (v.find("stay") != std::string::npos) return 1.f;

        // ── Reasoning style ──────────────────────────────────────────────
        if (v.find("probability") != std::string::npos) return 3.f;
        if (v.find("intuition") != std::string::npos) return 2.f;
        if (v.find("random") != std::string::npos) return 1.f;

        return -1.f;
    }
    // =========================================================================
    // ParseGenericRow
    // =========================================================================
    bool DataManager::ParseGenericRow(const Row& row,
        const SurveySchema& schema,
        GenericRespondent& out) const
    {
        for (const auto& col : schema.demographicCols)
            out.demographics[col] = GetField(row, col);

        for (const auto& col : schema.likertCols)
        {
            std::string raw = GetField(row, col);

            if (raw.empty())
            {
                // Column not found — key mismatch or genuinely missing cell.
                // Store as -1 so callers can distinguish missing from zero.
                out.likertValues[col] = -1.f;
                std::cout << "[ParseGenericRow] WARNING: empty field for col '"
                    << col << "'\n";
                continue;
            }

            float mapped = UniversalTextToScore(raw);

            if (mapped < 0.f)
            {
                // Answer was found but not recognized by any mapping rule.
                // Store as -1 and log so you can add the pattern later.
                out.likertValues[col] = -1.f;
                std::cout << "[ParseGenericRow] UNRECOGNIZED value: '"
                    << raw << "' in col '" << col << "'\n";
            }
            else
            {
                out.likertValues[col] = mapped;
            }
        }

        return true;
    }
    // =========================================================================
    // BuildDefaultScoreGroups
    // =========================================================================
    void DataManager::BuildDefaultScoreGroups()
    {
        scoreGroups_.clear();
        for (const auto& col : schema_.likertCols)
        {
            ScoreGroup g;
            g.name = col;
            g.columns = { col };
            g.reversed = false;
            scoreGroups_.push_back(std::move(g));
        }
    }

    // =========================================================================
    // RebuildGroups
    // =========================================================================
    void DataManager::RebuildGroups()
    {
        for (auto& g : scoreGroups_)
        {
            g.columns.erase(
                std::remove_if(g.columns.begin(), g.columns.end(),
                    [&](const std::string& col) {
                        return std::find(schema_.likertCols.begin(),
                            schema_.likertCols.end(), col)
                            == schema_.likertCols.end();
                    }),
                g.columns.end());
        }
        scoreGroups_.erase(
            std::remove_if(scoreGroups_.begin(), scoreGroups_.end(),
                [](const ScoreGroup& g) { return g.columns.empty(); }),
            scoreGroups_.end());
    }

    // =========================================================================
    // Schema Editor mutations
    // =========================================================================
    void DataManager::SetLikertColumnActive(const std::string& col, bool active)
    {
        auto& lc = schema_.likertCols;
        bool currently = std::find(lc.begin(), lc.end(), col) != lc.end();
        if (active && !currently)
        {
            lc.push_back(col);
            std::sort(lc.begin(), lc.end());
            ScoreGroup g; g.name = col; g.columns = { col }; g.reversed = false;
            scoreGroups_.push_back(std::move(g));
        }
        else if (!active && currently)
        {
            lc.erase(std::remove(lc.begin(), lc.end(), col), lc.end());
            RebuildGroups();
        }
    }

    void DataManager::SetLikertRange(int min, int max)
    {
        schema_.likertMin = min;
        schema_.likertMax = max;
    }

    void DataManager::AddScoreGroup(const ScoreGroup& g) { scoreGroups_.push_back(g); }

    void DataManager::RemoveScoreGroup(size_t index)
    {
        if (index < scoreGroups_.size())
            scoreGroups_.erase(scoreGroups_.begin() +
                static_cast<ptrdiff_t>(index));
    }

    void DataManager::UpdateScoreGroup(size_t index, const ScoreGroup& g)
    {
        if (index < scoreGroups_.size())
            scoreGroups_[index] = g;
    }

    // =========================================================================
    // GetActiveMetricNames / GetActiveColumnNames
    // =========================================================================
    std::vector<std::string> DataManager::GetActiveMetricNames() const
    {
        if (isSociologyMode_) return GetMetricNames();
        std::vector<std::string> names;
        names.reserve(scoreGroups_.size());
        for (const auto& g : scoreGroups_) names.push_back(g.name);
        return names;
    }

    std::vector<std::string> DataManager::GetActiveColumnNames() const
    {
        if (isSociologyMode_) return GetColumnNames();
        return schema_.allCols;
    }

    // =========================================================================
    // GetMetricColumn
    // =========================================================================
    std::vector<float> DataManager::GetMetricColumn(const std::string& metric) const
{
    if (isSociologyMode_)
    {
        std::vector<float> out;
        out.reserve(respondents_.size());
        for (const auto& r : respondents_)
        {
            if      (metric == "Exposure Score")      out.push_back(r.ExposureScore());
            else if (metric == "Normalization Score") out.push_back(r.NormalizationScore());
            else if (metric == "Platform Attitude")   out.push_back(r.PlatformAttitude());
            else if (metric == "RealWorld Score")     out.push_back(r.RealWorldScore());
            else if (metric == "Total Score")         out.push_back(r.TotalScore());
            else                                      out.push_back(0.f);
        }
        return out;
    }

    const ScoreGroup* group = nullptr;
    for (const auto& g : scoreGroups_)
        if (g.name == metric) { group = &g; break; }

    std::vector<float> out;
    out.reserve(genericRespondents_.size());
    if (!group) { out.assign(genericRespondents_.size(), 0.f); return out; }

    for (const auto& r : genericRespondents_)
    {
        float score = r.GroupScore(*group, schema_.likertMin, schema_.likertMax);
        if (score >= 0.f)
            out.push_back(score);
    }
    return out;
}
    // =========================================================================
    // Clear
    // =========================================================================
    void DataManager::Clear()
    {
        respondents_.clear();
        genericRespondents_.clear();
        scoreGroups_.clear();
        schema_ = SurveySchema{};
        isSociologyMode_ = true;
    }

    // =========================================================================
    // LoadTable
    // =========================================================================
    bool DataManager::LoadTable(const Table& raw, std::string& outError)
    {
        Clear();

        if (raw.empty()) {
            outError = "Empty table - nothing to load.";
            return false;
        }

        const Row& headerRow = raw.front();
        isSociologyMode_ = DetectSociologyMode(headerRow);

        // =====================================================================
        // SOCIOLOGY MODE
        // =====================================================================
        if (isSociologyMode_)
        {
            std::cout << "[LoadDataset] Sociology mode.\n";

            static const std::array<const char*, 15> kLikertCols = {
                "Q7","Q8","Q9","Q10","Q11","Q12","Q13","Q14",
                "Q15","Q16","Q17r","Q18","Q19","Q20","Q21"
            };

            size_t rowIdx = 0;
            for (size_t i = 1; i < raw.size(); ++i)
            {
                const auto& rawRow = raw[i];
                ++rowIdx;

                SurveyRespondent rec;
                rec.timestamp = "R" + std::to_string(rowIdx);
                rec.gender = Normalise(GetField(rawRow, "Gender"));
                rec.education = Normalise(GetField(rawRow, "Education"));
                rec.hours = Normalise(GetField(rawRow, "Hours"));
                rec.platform = Normalise(GetField(rawRow, "Platform"));
                rec.ageGroup = Normalise(GetField(rawRow, "Age"));
                rec.contentPref = Normalise(GetField(rawRow, "Content"));

                std::vector<std::string> likertTokens;
                likertTokens.reserve(15);
                for (const char* col : kLikertCols)
                    likertTokens.emplace_back(GetField(rawRow, col));

                std::cout << "[LoadDataset] Row " << rowIdx << " Likert tokens: ";
                for (const auto& t : likertTokens) std::cout << "'" << t << "' ";
                std::cout << "\n";

                std::array<int, 15> likert{};
                if (!ParseLikert(likertTokens, 0, likert)) {
                    std::cout << "[LoadDataset] Skipping row " << rowIdx << "\n";
                    continue;
                }
                rec.responses = likert;

                // Qualitative fields — use map_end() since Row::end() is for range-for
                auto it1 = rawRow.find("Qualitative1");
                auto it2 = rawRow.find("Qualitative2");
                if (it1 != rawRow.map_end()) rec.qualitative1 = it1->second;
                if (it2 != rawRow.map_end()) rec.qualitative2 = it2->second;

                rec.ComputeAnalytics();
                PrintRespondent(rec);
                respondents_.push_back(std::move(rec));
            }

            if (respondents_.empty()) {
                outError = "No valid rows were parsed - check Q7-Q21 and Q17r columns exist.";
                return false;
            }
            return true;
        }

        // =====================================================================
        // GENERIC MODE
        // =====================================================================
        std::cout << "[LoadDataset] Generic mode detected.\n";

        schema_.likertCols = DetectLikertColumns(headerRow);
        schema_.isSociologyMode = false;
        schema_.likertMin = 1;
        schema_.likertMax = 5;

        for (const auto& [col, _] : headerRow)
        {
            std::string trimmed = col;
            trimmed.erase(0, trimmed.find_first_not_of(" \t\n\r"));
            auto last = trimmed.find_last_not_of(" \t\n\r");
            if (last != std::string::npos) trimmed.erase(last + 1);
            schema_.allCols.push_back(trimmed);
            bool isLikert = std::find(schema_.likertCols.begin(),
                schema_.likertCols.end(), trimmed)
                != schema_.likertCols.end();
            if (!isLikert) schema_.demographicCols.push_back(trimmed);
        }

        int detectedMax = 5;
        for (size_t i = 1; i < raw.size() && i <= 20; ++i)
        {
            for (const auto& col : schema_.likertCols)
            {
                std::string v = GetField(raw[i], col);
                if (v.empty()) continue;
                try { int iv = std::stoi(v); if (iv > detectedMax) detectedMax = iv; }
                catch (...) {}
            }
        }
        schema_.likertMax = detectedMax;

        std::cout << "[LoadDataset] Generic: " << schema_.likertCols.size()
            << " Likert cols, scale 1-" << schema_.likertMax << "\n";

        size_t rowIdx = 0;
        for (size_t i = 1; i < raw.size(); ++i)
        {
            ++rowIdx;
            GenericRespondent rec;
            if (!ParseGenericRow(raw[i], schema_, rec))
            {
                std::cout << "[LoadDataset] Generic: skipping row " << rowIdx << "\n";
                continue;
            }
            genericRespondents_.push_back(std::move(rec));
        }

        if (genericRespondents_.empty()) {
            outError = "No valid rows were parsed. Check Q* columns contain numeric values.";
            return false;
        }

        BuildDefaultScoreGroups();
        std::cout << "[LoadDataset] Generic: loaded " << genericRespondents_.size()
            << " respondents, " << scoreGroups_.size() << " default groups.\n";
        return true;
    }

    // =========================================================================
    // AppendTable
    // =========================================================================
    bool DataManager::AppendTable(const Table& table, std::string& outError)
    {
        if (table.size() < 2) {
            outError = "AppendTable: table is empty or has no data rows.";
            return false;
        }

        if (isSociologyMode_)
        {
            static const std::array<const char*, 15> kLikertCols = {
                "Q7","Q8","Q9","Q10","Q11","Q12","Q13","Q14",
                "Q15","Q16","Q17r","Q18","Q19","Q20","Q21"
            };

            const size_t beforeCount = respondents_.size();
            size_t rowIdx = respondents_.size();

            for (size_t i = 1; i < table.size(); ++i)
            {
                const auto& rawRow = table[i];
                ++rowIdx;

                SurveyRespondent rec;
                rec.timestamp = "R" + std::to_string(rowIdx);
                rec.gender = Normalise(GetField(rawRow, "Gender"));
                rec.education = Normalise(GetField(rawRow, "Education"));
                rec.hours = Normalise(GetField(rawRow, "Hours"));
                rec.platform = Normalise(GetField(rawRow, "Platform"));
                rec.ageGroup = Normalise(GetField(rawRow, "Age"));
                rec.contentPref = Normalise(GetField(rawRow, "Content"));

                std::vector<std::string> likertTokens;
                likertTokens.reserve(15);
                for (const char* col : kLikertCols)
                    likertTokens.emplace_back(GetField(rawRow, col));

                std::array<int, 15> likert{};
                if (!ParseLikert(likertTokens, 0, likert)) {
                    respondents_.resize(beforeCount);
                    outError = "AppendTable: row " + std::to_string(i)
                        + " has invalid Likert values - append cancelled.";
                    return false;
                }
                rec.responses = likert;

                auto it1 = rawRow.find("Qualitative1");
                auto it2 = rawRow.find("Qualitative2");
                if (it1 != rawRow.map_end()) rec.qualitative1 = it1->second;
                if (it2 != rawRow.map_end()) rec.qualitative2 = it2->second;

                rec.ComputeAnalytics();
                respondents_.push_back(std::move(rec));
            }
            return true;
        }

        const size_t beforeCount = genericRespondents_.size();
        for (size_t i = 1; i < table.size(); ++i)
        {
            GenericRespondent rec;
            if (!ParseGenericRow(table[i], schema_, rec))
            {
                genericRespondents_.resize(beforeCount);
                outError = "AppendTable: row " + std::to_string(i)
                    + " has no valid Likert data - append cancelled.";
                return false;
            }
            genericRespondents_.push_back(std::move(rec));
        }
        return true;
    }

   
    

    // =========================================================================
    // ParseLikert
    // =========================================================================
    bool DataManager::ParseLikert(const std::vector<std::string>& tokens,
        size_t startIdx,
        std::array<int, 15>& out)
    {
        if (tokens.size() < startIdx + 15) return false;

        for (size_t i = 0; i < 15; ++i) {
            std::string t = tokens[startIdx + i];
            size_t first = t.find_first_not_of(" \t\n\r");
            size_t last = t.find_last_not_of(" \t\n\r");
            if (first == std::string::npos) { out[i] = 0; continue; }
            t = t.substr(first, last - first + 1);

            try {
                int val = std::stoi(t);
                if (val >= 1 && val <= 5) { out[i] = val; continue; }
            }
            catch (...) {}

            std::string norm = Normalise(t);
            if (norm.find("strongly agree") != std::string::npos) out[i] = 5;
            else if (norm.find("strongly disagree") != std::string::npos) out[i] = 1;
            else if (norm.find("disagree") != std::string::npos) out[i] = 2;
            else if (norm.find("agree") != std::string::npos) out[i] = 4;
            else if (norm.find("neutral") != std::string::npos) out[i] = 3;
            else out[i] = 0;
        }
        return true;
    }

    // =========================================================================
    // GetColumnNames
    // ========================================================F=================
    std::vector<std::string> DataManager::GetColumnNames() const {
        if (isSociologyMode_) {
            return { "Timestamp","Gender","Age","Education","Hours",
                     "Platform","Content","Q7","Q8","Q9","Q10","Q11",
                     "Q12","Q13","Q14","Q15","Q16","Q17r","Q18","Q19","Q20","Q21" };
        }
        return schema_.allCols;  // already populated in LoadTable() generic path
    }
    // =========================================================================
    // ParseRow (stub)
    // =========================================================================
    bool DataManager::ParseRow(const std::vector<std::string>& /*row*/,
        SurveyRespondent& /*out*/,
        std::string& outError)
    {
        outError = "ParseRow: not implemented - use AppendTable directly.";
        return false;
    }

} // namespace Statix