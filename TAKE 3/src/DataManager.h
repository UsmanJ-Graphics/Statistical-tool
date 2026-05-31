#pragma once

#include <string>
#include <vector>
#include <array>
#include <unordered_map>
#include "SurveyRespondent.h"
#include "FileImporter.h"
#include<iostream>
namespace Statix {

    // =========================================================================
    // ScoreGroup — a user-defined grouping of Likert columns into one metric.
    // In sociology mode these are auto-populated from the hardcoded sub-scores.
    // In generic mode the user builds them in the Schema Editor UI tab.
    // =========================================================================
    struct ScoreGroup
    {
        std::string              name;         // e.g. "Anxiety Scale"
        std::vector<std::string> columns;      // e.g. {"Q1","Q2","Q3"}
        bool                     reversed = false; // reverse-code entire group
    };

    // =========================================================================
    // SurveySchema — runtime-detected column layout.
    // Built once inside LoadTable(), exposed read-only to the UI.
    // =========================================================================
    struct SurveySchema
    {
        std::vector<std::string> demographicCols;  // non-Likert text columns
        std::vector<std::string> likertCols;        // detected Q* columns
        std::vector<std::string> allCols;           // every column in order
        int                      likertMin = 1;
        int                      likertMax = 5;
        bool                     isSociologyMode = false;
    };

    // =========================================================================
    // GenericRespondent — a schema-agnostic respondent row.
    // Used in generic mode; sociology mode keeps SurveyRespondent unchanged.
    // =========================================================================
    struct GenericRespondent
    {
        std::unordered_map<std::string, std::string> demographics;
        std::unordered_map<std::string, float>       likertValues;

        // Compute the mean score for a ScoreGroup.
        // Reverse coding: reversedValue = (max + min) - value
        float GroupScore(const ScoreGroup& g,
            int likertMin, int likertMax) const
        {
            if (g.columns.empty()) return 0.f;
            float sum = 0.f;
            int   count = 0;
            for (const auto& col : g.columns)
            {
                auto it = likertValues.find(col);
                if (it == likertValues.end()) continue;
                float v = it->second;
                if (g.reversed)
                    v = static_cast<float>(likertMax + likertMin) - v;
                sum += v;
                ++count;
            }
            for (const auto& col : g.columns)
            {
                auto it = likertValues.find(col);
                if (it == likertValues.end()) {
                    std::cout << "[GroupScore] MISSING col: '" << col << "'\n";
                    continue;
                }
                if (it->second < 0.f) continue;
                sum += it->second;
                ++count;
            }
            return count > 0 ? sum / static_cast<float>(count) : 0.f;
        }
    };

    // =========================================================================
    // DataManager
    // =========================================================================
    class DataManager
    {
    public:
        DataManager() = default;
        ~DataManager() = default;

        // ---------------------------------------------------------------------
        // Load / append
        // ---------------------------------------------------------------------
        bool LoadTable(const Table& raw, std::string& outError);
        bool AppendTable(const Table& table, std::string& outError);
        void Clear();

        // ---------------------------------------------------------------------
        // Sociology-mode query helpers (unchanged)
        // ---------------------------------------------------------------------
        const std::vector<SurveyRespondent>& GetRespondents() const
        {
            return respondents_;
        }

        // ---------------------------------------------------------------------
        // Generic-mode query helpers
        // ---------------------------------------------------------------------
        const std::vector<GenericRespondent>& GetGenericRespondents() const
        {
            return genericRespondents_;
        }

        // ---------------------------------------------------------------------
        // Shared helpers
        // ---------------------------------------------------------------------
        size_t RowCount() const
        {
            return isSociologyMode_
                ? respondents_.size()
                : genericRespondents_.size();
        }

        bool IsSociologyMode() const { return isSociologyMode_; }

        // Returns a float column for any currently active metric / score group.
        // In sociology mode: behaves exactly as before.
        // In generic mode:   computes GroupScore for the matching ScoreGroup.
        std::vector<float> GetMetricColumn(const std::string& metric) const;

        // Metric names for ImGui combo-boxes.
        // In sociology mode: returns the fixed 5 names (static, no instance needed).
        // In generic mode:   returns ScoreGroup names from the active groups.
        std::vector<std::string> GetActiveMetricNames() const;

        // Static accessor kept for backward compatibility with existing call sites
        // (application.cpp uses DataManager::GetMetricNames()).
        static std::vector<std::string> GetMetricNames()
        {
            return {
                "Exposure Score",
                "Normalization Score",
                "Platform Attitude",
                "RealWorld Score",
                "Total Score"
            };
        }

        // Column names used when writing pasted/text data to a temp CSV.
        // In sociology mode: returns the fixed schema (static).
        // In generic mode:   returns allCols from the detected schema.
        std::vector<std::string> GetColumnNames()const;
        std::vector<std::string>        GetActiveColumnNames() const;

        // ---------------------------------------------------------------------
        // Schema access — read-only for the UI
        // ---------------------------------------------------------------------
        const SurveySchema& GetSchema() const { return schema_; }


        const ScoreGroup* FindScoreGroup(const std::string& name) const
        {
            for (const auto& g : scoreGroups_)
                if (g.name == name) return &g;
            return nullptr;
        }
        // ---------------------------------------------------------------------
        // Schema Editor mutations — called from the Schema Editor UI tab.
        // All trigger a RebuildGroups() so GetMetricColumn() stays consistent.
        // ---------------------------------------------------------------------

        // Toggle a column in/out of the detected Likert set.
        void SetLikertColumnActive(const std::string& col, bool active);

        // Change the scale range (e.g. 1–7 instead of 1–5).
        void SetLikertRange(int min, int max);

        // Score group CRUD
        void AddScoreGroup(const ScoreGroup& g);
        void RemoveScoreGroup(size_t index);
        void UpdateScoreGroup(size_t index, const ScoreGroup& g);
        const std::vector<ScoreGroup>& GetScoreGroups() const { return scoreGroups_; }

        // Recompute all GenericRespondent scores after schema changes.
        // Called automatically by the mutation methods above; can also be
        // called manually from the UI after bulk edits.
        void RebuildGroups();

    private:
        // ---------------------------------------------------------------------
        // Sociology mode (original path — untouched)
        // ---------------------------------------------------------------------
        std::vector<SurveyRespondent> respondents_;

        static std::string Normalise(const std::string& s);
        static bool ParseLikert(const std::vector<std::string>& tokens,
            size_t startIdx,
            std::array<int, 15>& out);
        bool ParseRow(const std::vector<std::string>& row,
            SurveyRespondent& out,
            std::string& outError);

        // ---------------------------------------------------------------------
        // Generic mode
        // ---------------------------------------------------------------------
        std::vector<GenericRespondent> genericRespondents_;
        SurveySchema                   schema_;
        std::vector<ScoreGroup>        scoreGroups_;
        bool                           isSociologyMode_ = true;

        // Detect whether the loaded table looks like the sociology survey.
        static bool DetectSociologyMode(const Row& headerRow);

        // Auto-detect Likert columns from a header row.
        // A column is a Likert candidate if its name matches Q\d+ or Q\d+[a-z].
        static std::vector<std::string> DetectLikertColumns(const Row& headerRow);

        // Parse a single generic row into a GenericRespondent.
        bool ParseGenericRow(const Row& row,
            const SurveySchema& schema,
            GenericRespondent& out) const;

        // Build default ScoreGroups after generic load
        // (one group per Likert column, named after the column).
        void BuildDefaultScoreGroups();
    };

} // namespace Statix