#pragma once
#include <vector>
#include <string>
#include <algorithm>
#include <functional>
#include "imgui.h"
#include "SurveyRespondent.h"
#include "StatisticsEngine.h"
#include "DataManager.h"

namespace Statix {
    namespace UI {

        class ControlPanel
        {
        public:
            explicit ControlPanel(DataManager& dm)
                : dm_(dm)
            {
            }

            void Render()
            {
                if (ImGui::BeginTabBar("##ControlPanelTabs"))
                {
                    if (ImGui::BeginTabItem("Raw Spreadsheet"))
                    {
                        RenderSpreadsheetTab();
                        ImGui::EndTabItem();
                    }
                    if (ImGui::BeginTabItem("Descriptive Stats"))
                    {
                        RenderStatsTab();
                        ImGui::EndTabItem();
                    }
                    if (ImGui::BeginTabItem("Correlation & Regression"))
                    {
                        RenderCorrelationTab();
                        ImGui::EndTabItem();
                    }
                    ImGui::EndTabBar();
                }
            }

        private:
            // -----------------------------------------------------------------
            // Helpers
            // -----------------------------------------------------------------

            // Returns the current metric names depending on mode
            const std::vector<std::string>& MetricNames()
            {
                if (metricNamesDirty_)
                {
                    cachedMetricNames_ = dm_.GetActiveMetricNames();
                    // Build a vector of const char* ImGui needs for Combo
                    metricNamePtrs_.clear();
                    for (const auto& s : cachedMetricNames_)
                        metricNamePtrs_.push_back(s.c_str());
                    metricNamesDirty_ = false;
                }
                return cachedMetricNames_;
            }

            // Get a float column by metric name, with -1 values filtered out
            std::vector<float> GetColumn(const std::string& metric)
            {
                return dm_.GetMetricColumn(metric);  // already filters -1.f
            }

            // Build paired (x,y) vectors skipping missing values in either
            void GetPairedColumns(const std::string& mx, const std::string& my,
                std::vector<float>& xs, std::vector<float>& ys)
            {
                xs.clear(); ys.clear();

                if (dm_.IsSociologyMode())
                {
                    // Sociology: metrics are computed scores, always valid
                    xs = GetColumn(mx);
                    ys = GetColumn(my);
                    return;
                }

                // Generic: pair up per-respondent to handle missing values
                const auto& respondents = dm_.GetGenericRespondents();
                const auto& schema = dm_.GetSchema();
                const auto* gx = dm_.FindScoreGroup(mx);
                const auto* gy = dm_.FindScoreGroup(my);
                if (!gx || !gy) return;

                for (const auto& r : respondents)
                {
                    float x = r.GroupScore(*gx, schema.likertMin, schema.likertMax);
                    float y = r.GroupScore(*gy, schema.likertMin, schema.likertMax);
                    if (x >= 0.f && y >= 0.f)
                    {
                        xs.push_back(x);
                        ys.push_back(y);
                    }
                }
            }

            // -----------------------------------------------------------------
            // 1. Spreadsheet Tab
            // -----------------------------------------------------------------
            void RenderSpreadsheetTab()
            {
                const auto& cols = dm_.GetActiveColumnNames();
                if (cols.empty()) { ImGui::TextUnformatted("No data loaded."); return; }

                static ImGuiTableFlags flags =
                    ImGuiTableFlags_Resizable | ImGuiTableFlags_Borders |
                    ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
                    ImGuiTableFlags_ScrollX | ImGuiTableFlags_SizingFixedFit;

                ImGui::BeginChild("##SpreadsheetScroll", ImVec2(0, 0), false);
                if (ImGui::BeginTable("##Sheet", static_cast<int>(cols.size()), flags))
                {
                    for (const auto& c : cols)
                        ImGui::TableSetupColumn(c.c_str(), ImGuiTableColumnFlags_WidthStretch);
                    ImGui::TableHeadersRow();

                    if (dm_.IsSociologyMode())
                    {
                        for (const auto& r : dm_.GetRespondents())
                        {
                            ImGui::TableNextRow();
                            ImGui::TableNextColumn(); ImGui::TextUnformatted(r.timestamp.c_str());
                            ImGui::TableNextColumn(); ImGui::TextUnformatted(r.gender.c_str());
                            ImGui::TableNextColumn(); ImGui::TextUnformatted(r.ageGroup.c_str());
                            ImGui::TableNextColumn(); ImGui::TextUnformatted(r.education.c_str());
                            ImGui::TableNextColumn(); ImGui::TextUnformatted(r.hours.c_str());
                            ImGui::TableNextColumn(); ImGui::TextUnformatted(r.platform.c_str());
                            ImGui::TableNextColumn(); ImGui::TextUnformatted(r.contentPref.c_str());
                            for (int v : r.responses)
                            {
                                ImGui::TableNextColumn();
                                ImGui::Text("%d", v);
                            }
                        }
                    }
                    else
                    {
                        for (const auto& r : dm_.GetGenericRespondents())
                        {
                            ImGui::TableNextRow();
                            for (const auto& col : cols)
                            {
                                ImGui::TableNextColumn();
                                // Check demographics first
                                auto dit = r.demographics.find(col);
                                if (dit != r.demographics.end())
                                {
                                    ImGui::TextUnformatted(dit->second.c_str());
                                    continue;
                                }
                                // Then Likert values
                                auto lit = r.likertValues.find(col);
                                if (lit != r.likertValues.end() && lit->second >= 0.f)
                                    ImGui::Text("%.2f", lit->second);
                                else
                                    ImGui::TextUnformatted("—");
                            }
                        }
                    }
                    ImGui::EndTable();
                }
                ImGui::EndChild();
            }

            // -----------------------------------------------------------------
            // 2. Descriptive Stats Tab
            // -----------------------------------------------------------------
            void RenderStatsTab()
            {
                const auto& names = MetricNames();
                if (names.empty()) { ImGui::TextUnformatted("No data loaded."); return; }

                // Clamp selection if data reloaded with fewer metrics
                if (selectedStat_ >= static_cast<int>(names.size()))
                    selectedStat_ = 0;

                ImGui::PushItemWidth(-1);
                bool changed = ImGui::Combo("##StatCombo",
                    &selectedStat_,
                    metricNamePtrs_.data(),
                    static_cast<int>(metricNamePtrs_.size()));
                ImGui::PopItemWidth();

                if (changed || !statCacheValid_)
                {
                    const std::string& metric = names[selectedStat_];
                    auto col = GetColumn(metric);

                    if (col.empty())
                    {
                        cachedStats_ = "No valid data for: " + metric;
                    }
                    else
                    {
                        std::ostringstream oss;
                        oss << std::fixed << std::setprecision(3);
                        oss << "Metric : " << metric << "\n";
                        oss << "N      : " << col.size() << "\n";
                        oss << "Mean   : " << Stats::Mean(col) << "\n";
                        oss << "Median : " << Stats::Median(col) << "\n";
                        oss << "StdDev : " << Stats::StdDev(col) << "\n";
                        oss << "Var    : " << Stats::Variance(col) << "\n";
                        auto [mn, mx] = std::minmax_element(col.begin(), col.end());
                        oss << "Min    : " << *mn << "\n";
                        oss << "Max    : " << *mx << "\n";
                        oss << "Range  : " << (*mx - *mn) << "\n";
                        cachedStats_ = oss.str();
                    }
                    statCacheValid_ = true;
                }

                ImGui::BeginChild("##StatsCard", ImVec2(0, 0), true);
                ImGui::TextUnformatted(cachedStats_.c_str());
                ImGui::EndChild();
            }

            // -----------------------------------------------------------------
            // 3. Correlation & Regression Tab
            // -----------------------------------------------------------------
            void RenderCorrelationTab()
            {
                const auto& names = MetricNames();
                if (names.size() < 2)
                {
                    ImGui::TextUnformatted("Need at least 2 metrics for correlation.");
                    return;
                }

                // Clamp indices
                if (comboX_ >= static_cast<int>(names.size())) comboX_ = 0;
                if (comboY_ >= static_cast<int>(names.size())) comboY_ = 1;

                ImGui::PushItemWidth(-1);
                bool xChanged = ImGui::Combo("X##CorrX", &comboX_,
                    metricNamePtrs_.data(),
                    static_cast<int>(metricNamePtrs_.size()));
                bool yChanged = ImGui::Combo("Y##CorrY", &comboY_,
                    metricNamePtrs_.data(),
                    static_cast<int>(metricNamePtrs_.size()));
                ImGui::PopItemWidth();

                if (xChanged || yChanged || corrDirty_)
                {
                    const std::string& mx = names[comboX_];
                    const std::string& my = names[comboY_];

                    std::vector<float> xs, ys;
                    GetPairedColumns(mx, my, xs, ys);

                    if (xs.size() < 3)
                    {
                        corrValue_ = 0.f;
                        corrValid_ = false;
                        regrFormula_ = "Insufficient paired data (n < 3)";
                        rSquared_ = 0.f;
                    }
                    else
                    {
                        corrValue_ = Stats::Pearson(xs, ys);
                        corrValid_ = true;

                        auto reg = Stats::LinearRegression(xs, ys);
                        rSquared_ = reg.rSquared;

                        std::ostringstream f;
                        f << std::fixed << std::setprecision(4);
                        f << my << " = " << reg.slope << " * " << mx
                            << (reg.intercept >= 0.f ? " + " : " - ")
                            << std::abs(reg.intercept);
                        regrFormula_ = f.str();

                        pairCount_ = static_cast<int>(xs.size());
                    }
                    corrDirty_ = false;
                }

                // ── Correlation display ───────────────────────────────────────
                ImGui::Separator();
                ImGui::TextUnformatted("Pearson Correlation");
                ImGui::Separator();

                if (corrValid_)
                {
                    float r = corrValue_;
                    ImVec4 col = (r > 0.3f) ? ImVec4(0.2f, 0.8f, 0.2f, 1.f)
                        : (r < -0.3f) ? ImVec4(0.9f, 0.3f, 0.3f, 1.f)
                        : ImVec4(0.8f, 0.8f, 0.2f, 1.f);
                    ImGui::PushStyleColor(ImGuiCol_Text, col);
                    ImGui::Text("r = %.4f  (n = %d)", r, pairCount_);
                    ImGui::PopStyleColor();

                    // Interpretation
                    const char* interp =
                        std::abs(r) >= 0.7f ? "Strong" :
                        std::abs(r) >= 0.4f ? "Moderate" :
                        std::abs(r) >= 0.2f ? "Weak" : "Negligible";
                    const char* dir = r >= 0.f ? "positive" : "negative";
                    ImGui::Text("(%s %s correlation)", interp, dir);
                }
                else
                {
                    ImGui::TextUnformatted("Correlation undefined.");
                }

                // ── Regression display ────────────────────────────────────────
                ImGui::Separator();
                ImGui::TextUnformatted("Linear Regression");
                ImGui::Separator();
                ImGui::TextUnformatted(regrFormula_.c_str());
                if (corrValid_)
                    ImGui::Text("R² = %.4f", rSquared_);
            }

            // -----------------------------------------------------------------
            // Members
            // -----------------------------------------------------------------
            DataManager& dm_;

            // Metric name cache
            std::vector<std::string>  cachedMetricNames_;
            std::vector<const char*>  metricNamePtrs_;
            bool                      metricNamesDirty_ = true;

            // Stats tab
            int         selectedStat_ = 0;
            std::string cachedStats_;
            bool        statCacheValid_ = false;

            // Correlation tab
            int         comboX_ = 0, comboY_ = 1;
            float       corrValue_ = 0.f;
            bool        corrValid_ = false;
            bool        corrDirty_ = true;
            float       rSquared_ = 0.f;
            int         pairCount_ = 0;
            std::string regrFormula_;
        };

    } // namespace UI
}