// d:\STATS APP\TAKE 3\TAKE 3\src\UI.h
#pragma once
#include <vector>
#include <string>
#include "DataProcessor.h"
#include "BarChartRenderer.h"
#include "DataManager.h"      // needed for draw_schema_editor

namespace Statix {
    namespace UI {

        extern int         g_chartType;        // 0=Bar 1=Pie 2=Scatter 3=Histogram
        extern const char* chartTypeNames[];
        extern const int   chartTypeCount;

        // ── Core UI ──────────────────────────────────────────────────────────
        int  draw_sidebar(int& selectedMenu, int winHeight);

        void draw_hud(const char* columnName, int dataCount,
            float mean, float median, float stdDev, int sidebarWidth);

        void draw_bar_tooltip(int hoveredIndex, const std::vector<float>& values);

        // ── Chart renderers ───────────────────────────────────────────────────
        void render_pie_chart(const std::vector<float>& values,
            const std::vector<std::string>& labels);

        void render_scatter_plot(const std::vector<float>& xVals,
            const std::vector<float>& yVals);

        void render_histogram(const std::vector<float>& values, int bins = 10);

        // ── Schema Editor (tab 3) ─────────────────────────────────────────────
        // Non-const ref: calls DataManager mutation methods.
        void draw_schema_editor(Statix::DataManager& dm);

        // ── Legacy control panel ──────────────────────────────────────────────
        bool draw_control_panel(int& currentColumnIndex,
            const char** columns, int columnCount,
            float baseColor[4], float highlightColor[4],
            float fps,
            DataProcessor& processor,
            BarChartRenderer& chart,
            const std::vector<float>& hoverProgress);

    } // namespace UI
} // namespace Statix