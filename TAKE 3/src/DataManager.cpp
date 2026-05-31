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
    static std::string GetField(const Row& row, const std::string& colName)
    {
        std::string normTarget = colName;
        std::transform(normTarget.begin(), normTarget.end(),
            normTarget.begin(), ::tolower);
        normTarget.erase(0, normTarget.find_first_not_of(" \t\n\r"));
        auto e = normTarget.find_last_not_of(" \t\n\r");
        if (e != std::string::npos) normTarget.erase(e + 1);

        for (const auto& [key, val] : row)
        {
            std::string normKey = key;
            std::transform(normKey.begin(), normKey.end(),
                normKey.begin(), ::tolower);
            normKey.erase(0, normKey.find_first_not_of(" \t\n\r"));
            auto ek = normKey.find_last_not_of(" \t\n\r");
            if (ek != std::string::npos) normKey.erase(ek + 1);

            if (normKey == normTarget)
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
    // DetectLikertColumns
    // =========================================================================
    std::vector<std::string> DataManager::DetectLikertColumns(const Row& headerRow)
    {
        std::vector<std::string> result;
        std::regex qPattern(R"(^([Qq]\d+[a-zA-Z]?|[Mm]_\d+)$)");

        for (const auto& [col, _] : headerRow)
        {
            std::string trimmed = col;
            trimmed.erase(0, trimmed.find_first_not_of(" \t\n\r"));
            auto last = trimmed.find_last_not_of(" \t\n\r");
            if (last != std::string::npos) trimmed.erase(last + 1);
            if (std::regex_match(trimmed, qPattern))
                result.push_back(trimmed);
        }

        std::sort(result.begin(), result.end(),
            [](const std::string& a, const std::string& b)
            {
                auto numPart = [](const std::string& s) -> int {
                    size_t i = 1;
                    while (i < s.size() && std::isdigit(
                        static_cast<unsigned char>(s[i]))) ++i;
                    return std::stoi(s.substr(1, i - 1));
                    };
                return numPart(a) < numPart(b);
            });

        return result;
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

        bool anyLikert = false;
        for (const auto& col : schema.likertCols)
        {
            std::string raw = GetField(row, col);
            float val = 0.f;
            if (!raw.empty())
            {
                try {
                    val = static_cast<float>(std::stoi(raw));
                    anyLikert = true;
                }
                catch (...) {
                    std::string n = Normalise(raw);
                    std::transform(n.begin(), n.end(), n.begin(), ::tolower);
                    if (n.find("strongly agree") != std::string::npos) val = 5.f;
                    else if (n.find("agree") != std::string::npos) val = 4.f;
                    else if (n.find("neutral") != std::string::npos) val = 3.f;
                    else if (n.find("strongly disagree") != std::string::npos) val = 1.f;
                    else if (n.find("disagree") != std::string::npos) val = 2.f;
                    if (val > 0.f) anyLikert = true;
                }
            }
            out.likertValues[col] = val;
        }
        return anyLikert;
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
                if (metric == "Exposure Score")      out.push_back(r.ExposureScore());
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
            out.push_back(r.GroupScore(*group, schema_.likertMin, schema_.likertMax));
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
    // Normalise
    // =========================================================================
    std::string DataManager::Normalise(const std::string& s)
    {
        std::string out = s;
        const std::string enDash = "\xE2\x80\x93";
        size_t pos = 0;
        while ((pos = out.find(enDash, pos)) != std::string::npos) {
            out.replace(pos, enDash.length(), "-");
            ++pos;
        }
        while (!out.empty() && std::isspace(static_cast<unsigned char>(out.front())))
            out.erase(out.begin());
        while (!out.empty() && std::isspace(static_cast<unsigned char>(out.back())))
            out.pop_back();
        return out;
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
            else if (norm.find("agree") != std::string::npos) out[i] = 4;
            else if (norm.find("neutral") != std::string::npos) out[i] = 3;
            else if (norm.find("strongly disagree") != std::string::npos) out[i] = 1;
            else if (norm.find("disagree") != std::string::npos) out[i] = 2;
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