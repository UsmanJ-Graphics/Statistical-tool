/*=====================================================================
Full application entry point – OpenGL + Dear ImGui + Statistical UI.
------------------------------------------------------------------
This file:
* Opens a native Windows file-picker when the user clicks "Load Dataset".
* Parses CSV/XLSX via FileImporter -> DataManager.
* Computes all sub-scores automatically.
* Provides five ImGui tabs:
  0) Dashboard       (summary cards + group breakdown + raw table)
  1) Charts          (bar, pie, scatter, histogram)
  2) Analytics       (Pearson matrix, linear regression, descriptive stats)
  3) Schema Editor   (column roles, score groups, Likert range)
  4) Theme Settings  (colors, rounding, spacing)
  5) New Data From Text (paste CSV, load/append)

Generalisation changes applied in this revision
-------------------------------------------------
G-01  GetColumnNames() now returns schema_.allCols in generic mode
      instead of the hardcoded sociology list, so WritePasteToTemp()
      injects correct headers for any dataset.
G-02  Raw Record Matrix branches on IsSociologyMode():
      - sociology  → original 9-column fixed table (unchanged)
      - generic    → N-column table built from schema_.allCols,
                     reading demographics + likertValues directly.
G-03  GenderCache replaced by GroupByCache (generic group-by on the
      first demographic column).  Sociology mode reproduces the
      original gender breakdown as a special case.
G-04  Format-reference hint in the Text Input tab is now derived
      from DataManager::GetColumnNames() when a dataset is loaded,
      falling back to a generic placeholder otherwise.
G-05  DetectLikertColumns regex broadened to also match Item\d+,
      Scale\d+, Rating\d* patterns (delegated to DataManager).

Bug fixes carried forward from prior revision
---------------------------------------------
B-03  OpenPopup deferred to root ID-stack scope via bool flags.
B-04  metricNames index guarded by !metricNames.empty().
B-05  dataLoaded assigned exactly once per branch.
B-12  Temp CSV written to std::filesystem::temp_directory_path(),
      cleaned up after use.
B-14  lastLoadedInfo cleared after "Data Loaded" popup dismissed.
B-24  Column header for pasted data taken from DataManager schema.
B-31  Bar chart rendered via ImGui DrawList inside child window;
      raw OpenGL chartRenderer.draw() path removed.
=====================================================================*/

#include <windows.h>
#include <commdlg.h>
#pragma comment(lib, "Comdlg32.lib")

#include <iostream>
#include <iomanip>
#include <cstdlib>
#include <ctime>
#include <vector>
#include <string>
#include <sstream>
#include <fstream>
#include <filesystem>
#include <algorithm>
#include <numeric>
#include <map>

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include "Window.h"
#include "Shader.h"
#include "FileImporter.h"
#include "UI.h"
#include "SurveyRespondent.h"
#include "DataManager.h"
#include "Stats.h"
#include "BarChartRenderer.h"
#include "AxisRenderer.h"
#include "HoverDetector.h"

/*-----------------------------------------------------------------
  Helper – native Windows Open File dialog.
  Returns empty string if the user cancels.
-----------------------------------------------------------------*/
static std::string TriggerNativeFileBrowser()
{
    char szFile[260] = { 0 };
    OPENFILENAMEA ofn = { 0 };
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = nullptr;
    ofn.lpstrFile = szFile;
    ofn.nMaxFile = sizeof(szFile);
    ofn.lpstrFilter = "CSV and Excel Files\0*.csv;*.xlsx\0All Files\0*.*\0";
    ofn.nFilterIndex = 1;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;

    if (GetOpenFileNameA(&ofn))
        return std::string(szFile);
    return std::string();
}

/*-----------------------------------------------------------------
  G-01 FIX: WritePasteToTemp now calls dm.GetColumnNames() which
  returns schema_.allCols in generic mode, giving the correct
  header for any dataset rather than the hardcoded sociology list.
-----------------------------------------------------------------*/
static bool WritePasteToTemp(const char* pasteBuffer,
    const std::filesystem::path& tmpPath,
    const Statix::DataManager& dm,
    std::string& outError)
{
    if (!pasteBuffer || pasteBuffer[0] == '\0') {
        outError = "Text area is empty.";
        return false;
    }

    std::string firstLine;
    {
        std::istringstream ss(pasteBuffer);
        std::getline(ss, firstLine);
    }
    if (!firstLine.empty() && firstLine.back() == '\r')
        firstLine.pop_back();

    // If the first comma-delimited token contains any letter the
    // pasted text already has a header row – use it as-is.
    bool hasHeader = false;
    {
        std::string firstToken = firstLine.substr(0, firstLine.find(','));
        hasHeader = std::any_of(firstToken.begin(), firstToken.end(),
            [](unsigned char c) { return std::isalpha(c); });
    }

    std::ofstream tmp(tmpPath);
    if (!tmp.good()) {
        outError = "Failed to write temporary file.";
        return false;
    }

    if (!hasHeader) {
        // G-01: GetColumnNames() returns the correct columns for the
        // current mode (sociology fixed list OR schema_.allCols).
        const auto colNames = dm.GetColumnNames();
        for (size_t i = 0; i < colNames.size(); ++i) {
            if (i) tmp << ',';
            tmp << colNames[i];
        }
        tmp << '\n';
    }

    tmp << pasteBuffer;
    return tmp.good();
}

/*-----------------------------------------------------------------
  Statistical helpers
-----------------------------------------------------------------*/
static void ComputeStats(const std::vector<float>& data,
    float& outMean,
    float& outMedian,
    float& outVariance,
    float& outStdDev)
{
    using namespace Statix::Stats;
    outMean = Mean(data);
    outMedian = Median(data);
    outVariance = Variance(data);
    outStdDev = StdDev(data);
}

static float PearsonCorrelation(const std::vector<float>& X,
    const std::vector<float>& Y)
{
    return Statix::Stats::Pearson(X, Y);
}

static Statix::Stats::RegressionResult LinearFit(const std::vector<float>& X,
    const std::vector<float>& Y)
{
    return Statix::Stats::LinearRegression(X, Y);
}

/*-----------------------------------------------------------------
  Self-contained bar chart via ImGui DrawList.
-----------------------------------------------------------------*/
static int DrawBarChartImGui(ImDrawList* drawList,
    ImVec2                    origin,
    ImVec2                    size,
    const std::vector<float>& values,
    const std::vector<float>& progress,
    ImVec2                    mousePos,
    const float               colorBase[4],
    const float               colorHL[4],
    const std::string& columnName = "")
{
    if (values.empty() || size.x <= 0.f || size.y <= 0.f)
        return -1;

    const int   n = static_cast<int>(values.size());
    const float maxVal = *std::max_element(values.begin(), values.end());
    if (maxVal <= 0.f) return -1;

    // Layout margins
    const float titleH = 26.f;
    const float xLabelH = 20.f;
    const float yTitleW = 14.f;
    const float yLabelW = 52.f;

    const float plotX = origin.x + yTitleW + yLabelW;
    const float plotY = origin.y + titleH;
    const float plotW = size.x - yTitleW - yLabelW;
    const float plotH = size.y - titleH - xLabelH;

    if (plotW <= 0.f || plotH <= 0.f) return -1;

    const ImU32 colAxis = IM_COL32(160, 100, 220, 200);
    const ImU32 colTick = IM_COL32(200, 170, 255, 200);
    const ImU32 colGrid = IM_COL32(160, 100, 255, 22);
    const ImU32 colVal = IM_COL32(230, 210, 255, 255);
    const ImU32 colTitle = IM_COL32(230, 210, 255, 255);

    auto lerpColor = [](const float a[4], const float b[4], float t) -> ImU32 {
        return IM_COL32(
            static_cast<int>((a[0] + (b[0] - a[0]) * t) * 255.f),
            static_cast<int>((a[1] + (b[1] - a[1]) * t) * 255.f),
            static_cast<int>((a[2] + (b[2] - a[2]) * t) * 255.f),
            static_cast<int>((a[3] + (b[3] - a[3]) * t) * 255.f));
        };

    // Chart title
    if (!columnName.empty()) {
        ImVec2 tsz = ImGui::CalcTextSize(columnName.c_str());
        drawList->AddText(
            ImVec2(plotX + plotW * 0.5f - tsz.x * 0.5f, origin.y + 4.f),
            colTitle, columnName.c_str());
    }

    // Y-axis title
    {
        const char* ytitle = "Value";
        const float chH = ImGui::GetTextLineHeight();
        const int   len = static_cast<int>(std::strlen(ytitle));
        const float startY = plotY + plotH * 0.5f - chH * len * 0.5f;
        for (int ci = 0; ci < len; ++ci) {
            char ch[2] = { ytitle[ci], '\0' };
            float chW = ImGui::CalcTextSize(ch).x;
            drawList->AddText(
                ImVec2(origin.x + 2.f + (yTitleW - chW) * 0.5f, startY + ci * chH),
                colTick, ch);
        }
    }

    // Y ticks + grid lines
    const int kTicks = 5;
    for (int i = 0; i <= kTicks; ++i) {
        const float t = static_cast<float>(i) / kTicks;
        const float yPx = plotY + plotH - t * plotH;
        const float tickVal = t * maxVal;

        drawList->AddLine(ImVec2(plotX, yPx), ImVec2(plotX + plotW, yPx), colGrid, 1.f);
        drawList->AddLine(ImVec2(plotX - 5.f, yPx), ImVec2(plotX, yPx), colAxis, 1.5f);

        char buf[24];
        std::snprintf(buf, sizeof(buf), "%.1f", tickVal);
        ImVec2 tsz = ImGui::CalcTextSize(buf);
        drawList->AddText(ImVec2(plotX - 8.f - tsz.x, yPx - tsz.y * 0.5f), colTick, buf);
    }

    // Axis lines
    drawList->AddLine(ImVec2(plotX, plotY),
        ImVec2(plotX, plotY + plotH), colAxis, 2.f);
    drawList->AddLine(ImVec2(plotX, plotY + plotH),
        ImVec2(plotX + plotW, plotY + plotH), colAxis, 2.f);

    // Bars, value labels, X-axis labels
    const float barSlot = plotW / static_cast<float>(n);
    const float pad = barSlot * 0.12f;
    int hovered = -1;

    for (int i = 0; i < n; ++i) {
        const float norm = values[i] / maxVal;
        const float barHeight = norm * plotH;

        const float x0 = plotX + i * barSlot + pad;
        const float x1 = plotX + (i + 1) * barSlot - pad;
        const float y0 = plotY + plotH - barHeight;
        const float y1 = plotY + plotH;

        if (mousePos.x >= x0 && mousePos.x <= x1 &&
            mousePos.y >= y0 && mousePos.y <= y1)
            hovered = i;

        const float hp = (i < static_cast<int>(progress.size())) ? progress[i] : 0.f;
        drawList->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1),
            lerpColor(colorBase, colorHL, hp), 3.f);

        // Value label above bar
        {
            char buf[16];
            std::snprintf(buf, sizeof(buf), "%.1f", values[i]);
            ImVec2 tsz = ImGui::CalcTextSize(buf);
            const float tx = x0 + (x1 - x0) * 0.5f - tsz.x * 0.5f;
            const float ty = y0 - tsz.y - 2.f;
            if (ty > plotY)
                drawList->AddText(ImVec2(tx, ty), colVal, buf);
        }

        // X-axis label
        {
            char buf[20];
            std::snprintf(buf, sizeof(buf), "R-%d", i + 1);
            ImVec2 tsz = ImGui::CalcTextSize(buf);
            drawList->AddText(
                ImVec2(x0 + (x1 - x0) * 0.5f - tsz.x * 0.5f, plotY + plotH + 4.f),
                colTick, buf);
        }
    }

    return hovered;
}

/*=================================================================
  Main
=================================================================*/
int main()
{
    std::srand(static_cast<unsigned int>(std::time(nullptr)));

    //--------------------------------------------------------------
    // 1  Central data manager
    //--------------------------------------------------------------
    Statix::DataManager dataManager;

    //--------------------------------------------------------------
    // 2  OpenGL / GLFW window & Shaders
    //--------------------------------------------------------------
    Statix::Window window(1280, 720, "STATIX Engine - General Analytics Dashboard");

    Statix::Shader shader(Statix::Shader::kVertexShaderSrc,
        Statix::Shader::kFragmentShaderSrc);

    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO(); (void)io;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.Fonts->AddFontFromFileTTF("C:/Windows/Fonts/arial.ttf", 14.0f);
    ImGui::StyleColorsDark();

    ImGui_ImplGlfw_InitForOpenGL(window.get_handle(), true);
    ImGui_ImplOpenGL3_Init("#version 330");

    //--------------------------------------------------------------
    // 3  Rendering helpers
    //--------------------------------------------------------------
    Statix::BarChartRenderer chartRenderer(shader.get_id());
    Statix::AxisRenderer     axisRenderer;
    Statix::HoverDetector    hoverDetector;

    //--------------------------------------------------------------
    // 4  UI state
    //--------------------------------------------------------------
    int   selectedTab = 0;
    int   metricComboIdx = 0;
    int   xMetricIdx = 0;
    int   yMetricIdx = 1;
    bool  dataLoaded = false;
    std::string lastLoadedInfo;

    float colorBase[4] = { 0.42f, 0.14f, 0.82f, 1.0f };
    float colorHighlight[4] = { 0.10f, 0.88f, 0.88f, 1.0f };

    std::vector<std::string> metricNames = Statix::DataManager::GetMetricNames();

    //--------------------------------------------------------------
    // Analytics cache – rebuilt once on load, never inside render loop
    //--------------------------------------------------------------
    struct MetricCache {
        std::string        name;
        std::vector<float> values;
        float mean = 0.f, median = 0.f, variance = 0.f, stddev = 0.f;
        float minV = 0.f, maxV = 0.f;
    };

    // G-03: generic group-by cache replaces the hardcoded GenderCache
    struct GroupByCache {
        std::string                      colName;      // e.g. "Gender" or first demo col
        std::map<std::string, int>        counts;
        std::map<std::string, float>      avgTotal;    // average of last metric column
    };

    struct CorrCache {
        float r[5][5] = {};
    };

    std::vector<MetricCache> metricCache;
    GroupByCache             groupByCache;
    CorrCache                corrCache;

    //--------------------------------------------------------------
    // RebuildCache – call after every successful LoadTable / AppendTable
    //--------------------------------------------------------------
    auto RebuildCache = [&]()
        {
            metricCache.clear();
            for (const auto& mName : metricNames) {
                MetricCache mc;
                mc.name = mName;
                mc.values = dataManager.GetMetricColumn(mName);
                if (!mc.values.empty()) {
                    ComputeStats(mc.values, mc.mean, mc.median, mc.variance, mc.stddev);
                    mc.minV = *std::min_element(mc.values.begin(), mc.values.end());
                    mc.maxV = *std::max_element(mc.values.begin(), mc.values.end());
                }
                metricCache.push_back(std::move(mc));
            }

            // G-03: build generic group-by cache
            groupByCache = {};
            if (dataManager.IsSociologyMode()) {
                // Original sociology path: group by gender
                groupByCache.colName = "Gender";
                // Use the last metric (Total Score) for the average
                std::vector<float> totalVec;
                if (!metricNames.empty())
                    totalVec = dataManager.GetMetricColumn(metricNames.back());

                int idx = 0;
                for (const auto& r : dataManager.GetRespondents()) {
                    std::string g = r.gender;
                    if (g.empty()) g = "N/A";
                    groupByCache.counts[g]++;
                    if (idx < static_cast<int>(totalVec.size()))
                        groupByCache.avgTotal[g] += totalVec[idx];
                    ++idx;
                }
            }
            else {
                // Generic path: use first demographic column as group-by
                const auto& demoCols = dataManager.GetSchema().demographicCols;
                groupByCache.colName = demoCols.empty() ? "" : demoCols[0];

                if (!groupByCache.colName.empty()) {
                    // Average of the last available metric column
                    std::vector<float> totalVec;
                    if (!metricNames.empty())
                        totalVec = dataManager.GetMetricColumn(metricNames.back());

                    int idx = 0;
                    for (const auto& r : dataManager.GetGenericRespondents()) {
                        auto it = r.demographics.find(groupByCache.colName);
                        std::string key = (it != r.demographics.end() && !it->second.empty())
                            ? it->second : "N/A";
                        groupByCache.counts[key]++;
                        if (idx < static_cast<int>(totalVec.size()))
                            groupByCache.avgTotal[key] += totalVec[idx];
                        ++idx;
                    }
                }
            }
            // Normalise averages
            for (auto& [key, total] : groupByCache.avgTotal)
                if (groupByCache.counts.count(key) && groupByCache.counts[key] > 0)
                    total /= static_cast<float>(groupByCache.counts[key]);

            // Pearson matrix (up to 5x5)
            const int nm = static_cast<int>(metricCache.size());
            for (int row = 0; row < nm && row < 5; ++row)
                for (int col = 0; col < nm && col < 5; ++col)
                    corrCache.r[row][col] = (row == col) ? 1.f
                    : PearsonCorrelation(metricCache[row].values,
                        metricCache[col].values);
        };

    //--------------------------------------------------------------
    // B-03: deferred popup flags
    //--------------------------------------------------------------
    bool openPopup_FileLoadError = false;
    bool openPopup_DataValidationError = false;
    bool openPopup_ParseError = false;
    bool openPopup_DataLoaded = false;

    //==============================================================
    // Main loop
    //==============================================================
    while (!window.should_close())
    {
        window.poll_events();

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        // Reset deferred popup flags each frame
        openPopup_FileLoadError = false;
        openPopup_DataValidationError = false;
        openPopup_ParseError = false;
        openPopup_DataLoaded = false;

        //----------------------------------------------------------
        // 5  Top menu bar
        //----------------------------------------------------------
        if (ImGui::BeginMainMenuBar())
        {
            if (ImGui::BeginMenu("File"))
            {
                if (ImGui::MenuItem("Load Dataset..."))
                {
                    std::string path = TriggerNativeFileBrowser();
                    if (!path.empty()) {
                        std::cout << "[LoadDataset] Selected: " << path << "\n";
                        Statix::Table rawTable;
                        std::string   parseError;

                        if (!Statix::FileImporter::LoadFile(path, rawTable, parseError)) {
                            ImGui::SetClipboardText(parseError.c_str());
                            openPopup_FileLoadError = true;
                        }
                        else {
                            std::string loadError;
                            if (!dataManager.LoadTable(rawTable, loadError)) {
                                ImGui::SetClipboardText(loadError.c_str());
                                openPopup_DataValidationError = true;
                            }
                            else {
                                metricNames = dataManager.GetActiveMetricNames();
                                metricComboIdx = 0;
                                xMetricIdx = 0;
                                yMetricIdx = (metricNames.size() > 1) ? 1 : 0;
                                selectedTab = 1;
                                dataLoaded = true;
                                RebuildCache();

                                std::cout << "[LoadDataset] Rows: " << dataManager.RowCount()
                                    << ", metrics: " << metricNames.size()
                                    << ", mode: "
                                    << (dataManager.IsSociologyMode() ? "sociology" : "generic")
                                    << "\n";

                                if (!metricNames.empty()) {
                                    auto vec = dataManager.GetMetricColumn(metricNames[0]);
                                    chartRenderer.update_geometry(vec, hoverDetector.progress(),
                                        colorBase, colorHighlight);
                                }

                                lastLoadedInfo = "Loaded " + std::to_string(dataManager.RowCount())
                                    + " rows from " + path
                                    + "\nMode: "
                                    + (dataManager.IsSociologyMode() ? "Sociology" : "Generic");
                                openPopup_DataLoaded = true;
                            }
                        }
                    }
                }

                if (ImGui::MenuItem("Clear Dataset"))
                {
                    dataManager.Clear();
                    metricNames = Statix::DataManager::GetMetricNames();
                    metricComboIdx = 0;
                    xMetricIdx = 0;
                    yMetricIdx = 1;
                    dataLoaded = false;
                    metricCache.clear();
                    groupByCache = {};
                    corrCache = {};
                    lastLoadedInfo.clear();
                }

                ImGui::EndMenu();
            }
            ImGui::EndMainMenuBar();
        }

        //----------------------------------------------------------
        // B-03: OpenPopup calls at root scope
        //----------------------------------------------------------
        if (openPopup_FileLoadError)       ImGui::OpenPopup("File Load Error");
        if (openPopup_DataValidationError) ImGui::OpenPopup("Data Validation Error");
        if (openPopup_ParseError)          ImGui::OpenPopup("Parse Error");
        if (openPopup_DataLoaded)          ImGui::OpenPopup("Data Loaded");

        //==========================================================
        // Popups
        //==========================================================
        if (ImGui::BeginPopupModal("Data Loaded", nullptr,
            ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::Text("%s", lastLoadedInfo.c_str());
            if (ImGui::Button("OK")) {
                lastLoadedInfo.clear();   // B-14
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }

        if (ImGui::BeginPopupModal("File Load Error", nullptr,
            ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1),
                "Could not read the selected file.\nError copied to clipboard.");
            if (ImGui::Button("OK")) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }

        if (ImGui::BeginPopupModal("Parse Error", nullptr,
            ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1),
                "Failed to parse pasted text.\nError copied to clipboard.");
            if (ImGui::Button("OK")) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }

        if (ImGui::BeginPopupModal("Data Validation Error", nullptr,
            ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1),
                "The file contents were invalid.\nDetails copied to clipboard.");
            if (ImGui::Button("OK")) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }

        //----------------------------------------------------------
        // 6  No-data splash / quick paste panel
        //----------------------------------------------------------
        if (!dataLoaded)
        {
            ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(),
                ImGuiCond_Always, ImVec2(0.5f, 0.5f));
            ImGui::SetNextWindowSize(ImVec2(860, 420), ImGuiCond_Always);
            ImGui::Begin("No Data Loaded", nullptr,
                ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
                ImGuiWindowFlags_AlwaysAutoResize);

            ImGui::TextWrapped(
                "Load a CSV/XLSX using File > Load Dataset,\n"
                "or paste raw CSV rows below and click \"Parse Pasted Text\".\n\n"
                "STATIX auto-detects column types: any column whose name matches\n"
                "Q<n>, Q<n><letter>, Item<n>, Scale<n>, or Rating is treated as a\n"
                "Likert/numeric metric.  Everything else becomes a demographic column.");

            static char pasteBuffer[65536] = "";
            ImGui::InputTextMultiline("##paste", pasteBuffer,
                IM_ARRAYSIZE(pasteBuffer),
                ImVec2(-1, 200),
                ImGuiInputTextFlags_AllowTabInput);

            if (ImGui::Button("Parse Pasted Text"))
            {
                std::filesystem::path tmpPath =
                    std::filesystem::temp_directory_path() / "statix_pasted_data.csv";

                std::string writeErr;
                bool writeOk = WritePasteToTemp(pasteBuffer, tmpPath, dataManager, writeErr);

                if (!writeOk) {
                    ImGui::SetClipboardText(writeErr.c_str());
                    openPopup_ParseError = true;
                }
                else {
                    Statix::Table rawTable;
                    std::string   parseError;
                    if (!Statix::FileImporter::LoadFile(tmpPath.string(), rawTable, parseError)) {
                        ImGui::SetClipboardText(parseError.c_str());
                        openPopup_ParseError = true;
                    }
                    else {
                        std::string loadError;
                        if (!dataManager.LoadTable(rawTable, loadError)) {
                            ImGui::SetClipboardText(loadError.c_str());
                            openPopup_DataValidationError = true;
                        }
                        else {
                            metricNames = dataManager.GetActiveMetricNames();
                            metricComboIdx = 0;
                            xMetricIdx = 0;
                            yMetricIdx = (metricNames.size() > 1) ? 1 : 0;
                            selectedTab = 1;
                            dataLoaded = true;
                            RebuildCache();

                            if (!metricNames.empty()) {
                                auto vec = dataManager.GetMetricColumn(metricNames[0]);
                                chartRenderer.update_geometry(vec, hoverDetector.progress(),
                                    colorBase, colorHighlight);
                            }

                            lastLoadedInfo = "Loaded " + std::to_string(dataManager.RowCount())
                                + " rows from pasted text.\nMode: "
                                + (dataManager.IsSociologyMode() ? "Sociology" : "Generic");
                            openPopup_DataLoaded = true;
                        }
                    }
                    std::filesystem::remove(tmpPath);   // B-12
                }
            }
            ImGui::End();
        }

        //----------------------------------------------------------
        // 7  Main dashboard layout (sidebar + central view)
        //----------------------------------------------------------
        int winW, winH;
        window.get_size(winW, winH);
        int sidebarWidth = Statix::UI::draw_sidebar(selectedTab, winH);

        // Refresh metric names if schema editor changed groups
        if (dataLoaded) {
            auto freshNames = dataManager.GetActiveMetricNames();
            if (freshNames != metricNames) {
                metricNames = freshNames;
                RebuildCache();
            }
        }

        int fbW, fbH;
        window.get_framebuffer_size(fbW, fbH);
        const int sidebarPixelWidth =
            static_cast<int>(sidebarWidth *
                (static_cast<float>(fbW) / static_cast<float>(winW)));

        //==========================================================
        // 8  Tab-specific UI
        //==========================================================

        // ──────────────────────────────────────────────────────────
        // TAB 0 – DASHBOARD
        // ──────────────────────────────────────────────────────────
        if (selectedTab == 0)
        {
            ImGui::BeginChild("##dashboard", ImVec2(0, 0), false,
                ImGuiWindowFlags_AlwaysVerticalScrollbar);

            if (!dataLoaded) {
                ImGui::Spacing();
                ImGui::TextColored(ImVec4(0.55f, 0.45f, 0.75f, 1.f),
                    "No dataset loaded. Use File > Load Dataset to begin.");
            }
            else {
                // Title
                ImGui::Spacing();
                ImGui::TextColored(ImVec4(0.72f, 0.35f, 1.00f, 1.f),
                    "SURVEY DASHBOARD – %zu respondents  |  Mode: %s",
                    dataManager.RowCount(),
                    dataManager.IsSociologyMode() ? "Sociology" : "Generic");
                ImGui::Separator();
                ImGui::Spacing();

                // Per-metric summary cards (from cache)
                const float cardW = 230.f;
                const float cardH = 110.f;
                const float padX = 12.f;
                int         cardCol = 0;

                for (const auto& mc : metricCache) {
                    if (mc.values.empty()) continue;
                    if (cardCol > 0) ImGui::SameLine(0.f, padX);

                    ImGui::PushStyleColor(ImGuiCol_ChildBg,
                        ImVec4(0.14f, 0.10f, 0.26f, 1.f));
                    ImGui::BeginChild(mc.name.c_str(), ImVec2(cardW, cardH), true);

                    ImGui::TextColored(ImVec4(0.72f, 0.35f, 1.00f, 1.f),
                        "%s", mc.name.c_str());
                    ImGui::Separator();
                    ImGui::Text("Mean   : %.3f", mc.mean);
                    ImGui::Text("Std Dev: %.3f", mc.stddev);
                    ImGui::Text("Median : %.3f", mc.median);
                    ImGui::Text("Range  : %.2f – %.2f", mc.minV, mc.maxV);

                    ImGui::EndChild();
                    ImGui::PopStyleColor();

                    ++cardCol;
                    if (cardCol >= 4) cardCol = 0;
                }

                ImGui::Spacing();
                ImGui::Separator();
                ImGui::Spacing();

                // G-03: Generic group-by breakdown
                if (!groupByCache.colName.empty()) {
                    ImGui::TextColored(ImVec4(0.72f, 0.35f, 1.00f, 1.f),
                        "GROUP BREAKDOWN — %s", groupByCache.colName.c_str());
                    ImGui::Spacing();

                    const int nGroups = static_cast<int>(groupByCache.counts.size());
                    if (nGroups > 0) {
                        ImGui::Columns(nGroups, "##group_cols", true);
                        for (const auto& [label, count] : groupByCache.counts) {
                            ImGui::TextColored(ImVec4(0.4f, 0.8f, 1.f, 1.f),
                                "%s", label.c_str());
                            ImGui::Text("n = %d", count);
                            auto it = groupByCache.avgTotal.find(label);
                            if (it != groupByCache.avgTotal.end())
                                ImGui::Text("Avg Score: %.3f", it->second);
                            ImGui::NextColumn();
                        }
                        ImGui::Columns(1);
                    }
                }

                ImGui::Spacing();
                ImGui::Separator();
                ImGui::Spacing();

                // G-02: Raw Record Matrix — branches on mode
                ImGui::TextColored(ImVec4(0.72f, 0.35f, 1.00f, 1.f),
                    "RAW RECORD MATRIX");
                ImGui::Spacing();

                if (dataManager.IsSociologyMode())
                {
                    // ── Original sociology fixed-column table ─────────────
                    if (ImGui::BeginTable("##raw_table", 9,
                        ImGuiTableFlags_Borders |
                        ImGuiTableFlags_RowBg |
                        ImGuiTableFlags_ScrollX |
                        ImGuiTableFlags_ScrollY |
                        ImGuiTableFlags_SizingFixedFit,
                        ImVec2(0.f, 300.f)))
                    {
                        ImGui::TableSetupScrollFreeze(0, 1);
                        ImGui::TableSetupColumn("ID", ImGuiTableColumnFlags_WidthFixed, 40.f);
                        ImGui::TableSetupColumn("Gender", ImGuiTableColumnFlags_WidthFixed, 70.f);
                        ImGui::TableSetupColumn("Age", ImGuiTableColumnFlags_WidthFixed, 80.f);
                        ImGui::TableSetupColumn("Education", ImGuiTableColumnFlags_WidthFixed, 110.f);
                        ImGui::TableSetupColumn("Exposure", ImGuiTableColumnFlags_WidthFixed, 80.f);
                        ImGui::TableSetupColumn("Normaliz.", ImGuiTableColumnFlags_WidthFixed, 80.f);
                        ImGui::TableSetupColumn("Platform", ImGuiTableColumnFlags_WidthFixed, 80.f);
                        ImGui::TableSetupColumn("RealWorld", ImGuiTableColumnFlags_WidthFixed, 80.f);
                        ImGui::TableSetupColumn("Total", ImGuiTableColumnFlags_WidthFixed, 70.f);
                        ImGui::TableHeadersRow();

                        int rowN = 0;
                        for (const auto& r : dataManager.GetRespondents()) {
                            ++rowN;
                            ImGui::TableNextRow();
                            ImGui::TableSetColumnIndex(0); ImGui::Text("%d", rowN);
                            ImGui::TableSetColumnIndex(1); ImGui::TextUnformatted(r.gender.c_str());
                            ImGui::TableSetColumnIndex(2); ImGui::TextUnformatted(r.ageGroup.c_str());
                            ImGui::TableSetColumnIndex(3); ImGui::TextUnformatted(r.education.c_str());
                            ImGui::TableSetColumnIndex(4); ImGui::Text("%.2f", r.ExposureScore());
                            ImGui::TableSetColumnIndex(5); ImGui::Text("%.2f", r.NormalizationScore());
                            ImGui::TableSetColumnIndex(6); ImGui::Text("%.2f", r.PlatformAttitude());
                            ImGui::TableSetColumnIndex(7); ImGui::Text("%.2f", r.RealWorldScore());
                            ImGui::TableSetColumnIndex(8); ImGui::Text("%.2f", r.TotalScore());
                        }
                        ImGui::EndTable();
                    }
                }
                else
                {
                    // ── G-02: Generic N-column table ──────────────────────
                    const auto& allCols = dataManager.GetSchema().allCols;
                    const int   nCols = static_cast<int>(allCols.size());

                    if (nCols > 0 &&
                        ImGui::BeginTable("##raw_generic", nCols + 1,
                            ImGuiTableFlags_Borders |
                            ImGuiTableFlags_RowBg |
                            ImGuiTableFlags_ScrollX |
                            ImGuiTableFlags_ScrollY |
                            ImGuiTableFlags_SizingFixedFit,
                            ImVec2(0.f, 300.f)))
                    {
                        ImGui::TableSetupScrollFreeze(0, 1);
                        ImGui::TableSetupColumn("#",
                            ImGuiTableColumnFlags_WidthFixed, 40.f);
                        for (const auto& col : allCols)
                            ImGui::TableSetupColumn(col.c_str(),
                                ImGuiTableColumnFlags_WidthFixed, 90.f);
                        ImGui::TableHeadersRow();

                        int rowN = 0;
                        for (const auto& r : dataManager.GetGenericRespondents()) {
                            ++rowN;
                            ImGui::TableNextRow();
                            ImGui::TableSetColumnIndex(0);
                            ImGui::Text("%d", rowN);

                            for (int c = 0; c < nCols; ++c) {
                                ImGui::TableSetColumnIndex(c + 1);
                                const std::string& col = allCols[c];

                                auto dit = r.demographics.find(col);
                                if (dit != r.demographics.end()) {
                                    ImGui::TextUnformatted(dit->second.c_str());
                                }
                                else {
                                    auto lit = r.likertValues.find(col);
                                    if (lit != r.likertValues.end())
                                        ImGui::Text("%.0f", lit->second);
                                    else
                                        ImGui::TextUnformatted("-");
                                }
                            }
                        }
                        ImGui::EndTable();
                    }
                }
            }

            ImGui::EndChild();
        }

        // ──────────────────────────────────────────────────────────
        // TAB 1 – CHARTS
        // ──────────────────────────────────────────────────────────
        else if (selectedTab == 1)
        {
            if (!metricNames.empty()) {
                ImGui::BeginChild("##full_chart_area", ImVec2(0, 0), false);
                if (!dataLoaded || metricNames.empty() || metricCache.empty()) {
                    ImGui::Spacing();
                    ImGui::TextColored(ImVec4(0.55f, 0.45f, 0.75f, 1.f),
                        "No dataset loaded. Use File > Load Dataset to begin.");
                    ImGui::EndChild();
                }
                else {
                    // Controls row
                    ImGui::Text("Metric:");
                    ImGui::SameLine();
                    std::vector<const char*> comboItems;
                    for (const auto& n : metricNames) comboItems.push_back(n.c_str());

                    if (metricComboIdx >= static_cast<int>(metricNames.size()))
                        metricComboIdx = 0;

                    ImGui::Combo("##metric_combo", &metricComboIdx,
                        comboItems.data(), static_cast<int>(comboItems.size()));
                    ImGui::SameLine();
                    ImGui::Combo("Chart Type", &Statix::UI::g_chartType,
                        Statix::UI::chartTypeNames, Statix::UI::chartTypeCount);

                    ImGui::Separator();
                    ImGui::Spacing();

                    if (metricComboIdx >= static_cast<int>(metricCache.size()))
                        metricComboIdx = 0;
                    const auto& activeVals = metricCache[metricComboIdx].values;

                    switch (Statix::UI::g_chartType)
                    {
                    case 0: // Bar Chart (B-31 fix: ImGui DrawList)
                    {
                        const ImVec2 canvasPos = ImGui::GetCursorScreenPos();
                        const ImVec2 canvasSize = ImGui::GetContentRegionAvail();

                        ImGui::InvisibleButton("##bar_canvas", canvasSize);

                        const ImVec2 mousePos = ImGui::GetIO().MousePos;
                        hoverDetector.resize(activeVals.size());

                        ImDrawList* dl = ImGui::GetWindowDrawList();

                        const int hoveredBar = DrawBarChartImGui(
                            dl, canvasPos, canvasSize,
                            activeVals, hoverDetector.progress(),
                            mousePos, colorBase, colorHighlight,
                            metricNames[metricComboIdx]);

                        hoverDetector.tick(ImGui::GetIO().DeltaTime, hoveredBar);
                        Statix::UI::draw_bar_tooltip(hoveredBar, activeVals);
                        break;
                    }

                    case 1: // Pie Chart
                        Statix::UI::render_pie_chart(activeVals, { "Low", "Medium", "High" });
                        break;

                    case 2: // Scatter Plot
                    {
                        if (xMetricIdx >= static_cast<int>(metricCache.size())) xMetricIdx = 0;
                        if (yMetricIdx >= static_cast<int>(metricCache.size())) yMetricIdx = 0;

                        std::vector<const char*> scatterCombo;
                        for (const auto& n : metricNames) scatterCombo.push_back(n.c_str());

                        ImGui::Text("X Axis:");
                        ImGui::SameLine();
                        ImGui::SetNextItemWidth(160.f);
                        ImGui::Combo("##scatterX", &xMetricIdx,
                            scatterCombo.data(), static_cast<int>(scatterCombo.size()));
                        ImGui::SameLine(0.f, 20.f);
                        ImGui::Text("Y Axis:");
                        ImGui::SameLine();
                        ImGui::SetNextItemWidth(160.f);
                        ImGui::Combo("##scatterY", &yMetricIdx,
                            scatterCombo.data(), static_cast<int>(scatterCombo.size()));

                        ImGui::Spacing();
                        Statix::UI::render_scatter_plot(
                            metricCache[xMetricIdx].values,
                            metricCache[yMetricIdx].values);
                        break;
                    }

                    case 3: // Histogram
                        Statix::UI::render_histogram(activeVals, 10);
                        break;
                    }

                    ImGui::EndChild();
                }
            }
        }

        // ──────────────────────────────────────────────────────────
        // TAB 2 – ANALYTICS
        // ──────────────────────────────────────────────────────────
        else if (selectedTab == 2)
        {
            ImGui::BeginChild("##modeling", ImVec2(0, 0), false,
                ImGuiWindowFlags_AlwaysVerticalScrollbar);

            if (!dataLoaded) {
                ImGui::Spacing();
                ImGui::TextColored(ImVec4(0.55f, 0.45f, 0.75f, 1.f),
                    "No dataset loaded. Use File > Load Dataset to begin.");
            }
            else {
                ImGui::Spacing();
                ImGui::TextColored(ImVec4(0.72f, 0.35f, 1.00f, 1.f),
                    "ANALYTICS SETTINGS");
                ImGui::Separator();
                ImGui::Spacing();

                // ── Pearson correlation matrix ────────────────────
                ImGui::TextColored(ImVec4(0.72f, 0.35f, 1.00f, 1.f),
                    "PEARSON CORRELATION MATRIX");
                ImGui::Spacing();
                ImGui::TextColored(ImVec4(0.55f, 0.45f, 0.75f, 1.f),
                    "r values across metrics  (n = %zu)", dataManager.RowCount());
                ImGui::Spacing();

                const int nm = static_cast<int>(metricCache.size());
                if (ImGui::BeginTable("##corr_matrix", nm + 1,
                    ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                    ImGuiTableFlags_SizingFixedFit))
                {
                    ImGui::TableSetupColumn("",
                        ImGuiTableColumnFlags_WidthFixed, 130.f);
                    for (const auto& mc : metricCache)
                        ImGui::TableSetupColumn(mc.name.c_str(),
                            ImGuiTableColumnFlags_WidthFixed, 100.f);
                    ImGui::TableHeadersRow();

                    for (int row = 0; row < nm; ++row) {
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::TextColored(ImVec4(0.72f, 0.35f, 1.00f, 1.f),
                            "%s", metricCache[row].name.c_str());
                        for (int col = 0; col < nm; ++col) {
                            ImGui::TableSetColumnIndex(col + 1);
                            float rv = corrCache.r[row][col];
                            if (row == col) {
                                ImGui::TextColored(ImVec4(0.5f, 0.5f, 0.5f, 1.f), "1.000");
                            }
                            else {
                                ImVec4 rCol;
                                if (rv > 0.5f) rCol = ImVec4(0.10f, 0.92f, 0.88f, 1.f);
                                else if (rv > 0.2f) rCol = ImVec4(0.65f, 0.40f, 1.00f, 1.f);
                                else if (rv < -0.5f) rCol = ImVec4(1.0f, 0.25f, 0.65f, 1.f);
                                else if (rv < -0.2f) rCol = ImVec4(1.0f, 0.55f, 0.85f, 1.f);
                                else                 rCol = ImVec4(0.75f, 0.68f, 0.95f, 1.f);
                                ImGui::TextColored(rCol, "%.3f", rv);
                            }
                        }
                    }
                    ImGui::EndTable();
                }

                ImGui::Spacing();
                ImGui::Separator();
                ImGui::Spacing();

                // ── Linear Regression ────────────────────────────
                ImGui::TextColored(ImVec4(0.72f, 0.35f, 1.00f, 1.f),
                    "LINEAR REGRESSION");
                ImGui::Spacing();

                std::vector<const char*> mCombo;
                for (const auto& n : metricNames) mCombo.push_back(n.c_str());

                ImGui::Text("Independent (X):");
                ImGui::SameLine();
                ImGui::SetNextItemWidth(180.f);
                ImGui::Combo("##regX", &xMetricIdx,
                    mCombo.data(), static_cast<int>(mCombo.size()));

                ImGui::Text("Dependent   (Y):");
                ImGui::SameLine();
                ImGui::SetNextItemWidth(180.f);
                ImGui::Combo("##regY", &yMetricIdx,
                    mCombo.data(), static_cast<int>(mCombo.size()));

                ImGui::Spacing();

                if (xMetricIdx != yMetricIdx &&
                    xMetricIdx < static_cast<int>(metricCache.size()) &&
                    yMetricIdx < static_cast<int>(metricCache.size()))
                {
                    const std::vector<float>& X = metricCache[xMetricIdx].values;
                    const std::vector<float>& Y = metricCache[yMetricIdx].values;

                    auto  reg = LinearFit(X, Y);
                    float r = PearsonCorrelation(X, Y);

                    ImGui::PushStyleColor(ImGuiCol_ChildBg,
                        ImVec4(0.12f, 0.09f, 0.22f, 1.f));
                    ImGui::BeginChild("##reg_result", ImVec2(0.f, 110.f), true);

                    ImGui::TextColored(ImVec4(0.72f, 0.35f, 1.00f, 1.f),
                        "%s  →  %s",
                        metricNames[xMetricIdx].c_str(),
                        metricNames[yMetricIdx].c_str());
                    ImGui::Separator();
                    ImGui::Text("Formula : Y = %.4f * X  +  %.4f",
                        reg.slope, reg.intercept);
                    ImGui::Text("Pearson r: %.4f", r);
                    ImGui::Text("R^2      : %.4f", reg.rSquared);

                    float       absR = std::fabs(r);
                    const char* strength = absR >= 0.7f ? "Strong"
                        : absR >= 0.4f ? "Moderate"
                        : absR >= 0.2f ? "Weak" : "Negligible";
                    const char* direction = r >= 0.f ? "positive" : "negative";
                    ImGui::TextColored(ImVec4(0.45f, 0.90f, 1.00f, 1.f),
                        "Interpretation: %s %s correlation", strength, direction);

                    ImGui::EndChild();
                    ImGui::PopStyleColor();

                    // Scatter with regression line overlay
                    ImGui::Spacing();
                    ImGui::TextColored(ImVec4(0.75f, 0.60f, 1.00f, 1.f),
                        "Scatter with regression line:");
                    ImGui::Spacing();

                    const float plotW = ImGui::GetContentRegionAvail().x;
                    const float plotH = 200.f;
                    const float margin = 10.f;

                    float minX = *std::min_element(X.begin(), X.end());
                    float maxX = *std::max_element(X.begin(), X.end());
                    float minY = *std::min_element(Y.begin(), Y.end());
                    float maxY = *std::max_element(Y.begin(), Y.end());
                    if (maxX - minX < 1e-5f) { minX -= .5f; maxX += .5f; }
                    if (maxY - minY < 1e-5f) { minY -= .5f; maxY += .5f; }

                    ImVec2      origin = ImGui::GetCursorScreenPos();
                    ImDrawList* dl = ImGui::GetWindowDrawList();

                    dl->AddRectFilled(origin,
                        ImVec2(origin.x + plotW, origin.y + plotH),
                        IM_COL32(18, 12, 38, 220));
                    dl->AddRect(origin,
                        ImVec2(origin.x + plotW, origin.y + plotH),
                        IM_COL32(100, 60, 180, 160));

                    auto toPixel = [&](float x, float y) -> ImVec2 {
                        float px = origin.x + margin
                            + (x - minX) / (maxX - minX) * (plotW - margin * 2.f);
                        float py = origin.y + (plotH - margin)
                            - (y - minY) / (maxY - minY) * (plotH - margin * 2.f);
                        return ImVec2(px, py);
                        };

                    for (size_t i = 0; i < X.size(); ++i)
                        dl->AddCircleFilled(toPixel(X[i], Y[i]), 4.f,
                            IM_COL32(220, 80, 255, 220));

                    float yAtMin = reg.slope * minX + reg.intercept;
                    float yAtMax = reg.slope * maxX + reg.intercept;
                    dl->AddLine(toPixel(minX, yAtMin), toPixel(maxX, yAtMax),
                        IM_COL32(0, 230, 230, 220), 2.f);

                    char buf[24];
                    std::snprintf(buf, sizeof(buf), "%.1f", minX);
                    dl->AddText(ImVec2(origin.x + margin, origin.y + plotH - 16.f),
                        IM_COL32(180, 140, 255, 200), buf);
                    std::snprintf(buf, sizeof(buf), "%.1f", maxX);
                    ImVec2 tsz = ImGui::CalcTextSize(buf);
                    dl->AddText(
                        ImVec2(origin.x + plotW - margin - tsz.x,
                            origin.y + plotH - 16.f),
                        IM_COL32(180, 140, 255, 200), buf);

                    ImGui::Dummy(ImVec2(plotW, plotH + 8.f));
                }
                else {
                    ImGui::TextColored(ImVec4(0.8f, 0.5f, 0.3f, 1.f),
                        "Select different metrics for X and Y.");
                }

                ImGui::Spacing();
                ImGui::Separator();
                ImGui::Spacing();

                // ── Descriptive statistics table ─────────────────
                ImGui::TextColored(ImVec4(0.72f, 0.35f, 1.00f, 1.f),
                    "DESCRIPTIVE STATISTICS");
                ImGui::Spacing();

                if (ImGui::BeginTable("##desc_stats", 7,
                    ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                    ImGuiTableFlags_SizingFixedFit))
                {
                    ImGui::TableSetupColumn("Metric", ImGuiTableColumnFlags_WidthFixed, 140.f);
                    ImGui::TableSetupColumn("Mean", ImGuiTableColumnFlags_WidthFixed, 70.f);
                    ImGui::TableSetupColumn("Median", ImGuiTableColumnFlags_WidthFixed, 70.f);
                    ImGui::TableSetupColumn("Std Dev", ImGuiTableColumnFlags_WidthFixed, 70.f);
                    ImGui::TableSetupColumn("Variance", ImGuiTableColumnFlags_WidthFixed, 80.f);
                    ImGui::TableSetupColumn("Min", ImGuiTableColumnFlags_WidthFixed, 60.f);
                    ImGui::TableSetupColumn("Max", ImGuiTableColumnFlags_WidthFixed, 60.f);
                    ImGui::TableHeadersRow();

                    for (const auto& mc : metricCache) {
                        if (mc.values.empty()) continue;
                        ImGui::TableNextRow();
                        ImGui::TableSetColumnIndex(0);
                        ImGui::TextColored(ImVec4(0.72f, 0.35f, 1.00f, 1.f),
                            "%s", mc.name.c_str());
                        ImGui::TableSetColumnIndex(1); ImGui::Text("%.3f", mc.mean);
                        ImGui::TableSetColumnIndex(2); ImGui::Text("%.3f", mc.median);
                        ImGui::TableSetColumnIndex(3); ImGui::Text("%.3f", mc.stddev);
                        ImGui::TableSetColumnIndex(4); ImGui::Text("%.3f", mc.variance);
                        ImGui::TableSetColumnIndex(5); ImGui::Text("%.2f", mc.minV);
                        ImGui::TableSetColumnIndex(6); ImGui::Text("%.2f", mc.maxV);
                    }
                    ImGui::EndTable();
                }
            }

            ImGui::EndChild();
        }

        // ──────────────────────────────────────────────────────────
        // TAB 3 – SCHEMA EDITOR
        // ──────────────────────────────────────────────────────────
        else if (selectedTab == 3)
        {
            Statix::UI::draw_schema_editor(dataManager);
        }

        // ──────────────────────────────────────────────────────────
        // TAB 4 – THEME SETTINGS
        // ──────────────────────────────────────────────────────────
        else if (selectedTab == 4)
        {
            ImGui::BeginChild("##theme_settings", ImVec2(0, 0), false,
                ImGuiWindowFlags_AlwaysVerticalScrollbar);

            ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.72f, 0.35f, 1.00f, 1.f), "THEME SETTINGS");
            ImGui::Separator();
            ImGui::Spacing();

            // Bar chart colors
            ImGui::TextColored(ImVec4(0.75f, 0.60f, 1.00f, 1.f), "Bar Chart Colors");
            ImGui::Spacing();
            ImGui::ColorEdit4("Bar Base Color", colorBase);
            ImGui::ColorEdit4("Bar Highlight Color", colorHighlight);

            ImGui::Spacing();
            ImGui::Text("Gradient Preview:");
            ImGui::SameLine();
            {
                ImDrawList* dl = ImGui::GetWindowDrawList();
                ImVec2 p = ImGui::GetCursorScreenPos();
                const float pw = 200.f, ph = 20.f;
                ImU32 left = IM_COL32((int)(colorBase[0] * 255), (int)(colorBase[1] * 255),
                    (int)(colorBase[2] * 255), (int)(colorBase[3] * 255));
                ImU32 right = IM_COL32((int)(colorHighlight[0] * 255), (int)(colorHighlight[1] * 255),
                    (int)(colorHighlight[2] * 255), (int)(colorHighlight[3] * 255));
                dl->AddRectFilledMultiColor(p, ImVec2(p.x + pw, p.y + ph),
                    left, right, right, left);
                dl->AddRect(p, ImVec2(p.x + pw, p.y + ph),
                    IM_COL32(160, 100, 220, 180), 4.f);
                ImGui::Dummy(ImVec2(pw + 4.f, ph + 4.f));
            }

            ImGui::Spacing();
            if (ImGui::Button("Reset Bar Colors to Default")) {
                colorBase[0] = 0.42f; colorBase[1] = 0.14f;
                colorBase[2] = 0.82f; colorBase[3] = 1.0f;
                colorHighlight[0] = 0.10f; colorHighlight[1] = 0.88f;
                colorHighlight[2] = 0.88f; colorHighlight[3] = 1.0f;
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            // Window / UI colors
            ImGui::TextColored(ImVec4(0.75f, 0.60f, 1.00f, 1.f), "Window & UI Colors");
            ImGui::Spacing();

            ImGuiStyle& style = ImGui::GetStyle();
            static float winBg[4] = { 0.09f, 0.07f, 0.16f, 1.f };
            static float accentViolet[4] = { 0.72f, 0.35f, 1.00f, 1.f };
            static float accentCyan[4] = { 0.10f, 0.88f, 0.88f, 1.f };
            static float textColor[4] = { 0.95f, 0.92f, 1.00f, 1.f };
            static float frameBg[4] = { 0.18f, 0.12f, 0.32f, 1.f };
            static float menuBarBg[4] = { 0.14f, 0.08f, 0.28f, 1.f };

            bool changed = false;
            if (ImGui::ColorEdit4("Window Background", winBg))     changed = true;
            if (ImGui::ColorEdit4("Accent – Violet", accentViolet)) changed = true;
            if (ImGui::ColorEdit4("Accent – Cyan", accentCyan))  changed = true;
            if (ImGui::ColorEdit4("Text Color", textColor))  changed = true;
            if (ImGui::ColorEdit4("Frame Background", frameBg))    changed = true;
            if (ImGui::ColorEdit4("Menu Bar", menuBarBg))  changed = true;

            if (changed) {
                style.Colors[ImGuiCol_WindowBg] = ImVec4(winBg[0], winBg[1], winBg[2], winBg[3]);
                style.Colors[ImGuiCol_ChildBg] = ImVec4(winBg[0] + .02f, winBg[1] + .02f, winBg[2] + .04f, 1.f);
                style.Colors[ImGuiCol_PopupBg] = ImVec4(winBg[0] + .03f, winBg[1] + .02f, winBg[2] + .06f, .97f);
                style.Colors[ImGuiCol_MenuBarBg] = ImVec4(menuBarBg[0], menuBarBg[1], menuBarBg[2], menuBarBg[3]);
                style.Colors[ImGuiCol_Text] = ImVec4(textColor[0], textColor[1], textColor[2], textColor[3]);
                style.Colors[ImGuiCol_FrameBg] = ImVec4(frameBg[0], frameBg[1], frameBg[2], frameBg[3]);
                style.Colors[ImGuiCol_FrameBgHovered] = ImVec4(frameBg[0] + .12f, frameBg[1] + .03f, frameBg[2] + .23f, 1.f);
                style.Colors[ImGuiCol_FrameBgActive] = ImVec4(frameBg[0] + .22f, frameBg[1] + .06f, frameBg[2] + .38f, 1.f);
                style.Colors[ImGuiCol_Button] = ImVec4(accentViolet[0] * .5f, accentViolet[1] * .4f, accentViolet[2] * .8f, 1.f);
                style.Colors[ImGuiCol_ButtonHovered] = ImVec4(accentCyan[0], accentCyan[1], accentCyan[2], 1.f);
                style.Colors[ImGuiCol_ButtonActive] = ImVec4(accentCyan[0] * .8f, accentCyan[1], accentCyan[2] * .9f, 1.f);
                style.Colors[ImGuiCol_Header] = ImVec4(accentViolet[0] * .42f, accentViolet[1] * .2f, accentViolet[2] * .73f, 1.f);
                style.Colors[ImGuiCol_HeaderHovered] = ImVec4(accentViolet[0] * .58f, accentViolet[1] * .25f, accentViolet[2] * .97f, 1.f);
                style.Colors[ImGuiCol_HeaderActive] = ImVec4(accentCyan[0], accentCyan[1] * .80f, accentCyan[2], 1.f);
                style.Colors[ImGuiCol_Separator] = ImVec4(accentViolet[0] * .76f, accentViolet[1] * .35f, accentViolet[2], .55f);
                style.Colors[ImGuiCol_Border] = ImVec4(accentViolet[0] * .76f, accentViolet[1] * .35f, accentViolet[2], .45f);
                style.Colors[ImGuiCol_ScrollbarGrab] = ImVec4(accentViolet[0] * .63f, accentViolet[1] * .28f, accentViolet[2], 1.f);
                style.Colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(accentViolet[0] * .76f, accentViolet[1] * .39f, accentViolet[2], 1.f);
                style.Colors[ImGuiCol_ScrollbarGrabActive] = ImVec4(accentCyan[0], accentCyan[1], accentCyan[2], 1.f);
                style.Colors[ImGuiCol_TableHeaderBg] = ImVec4(accentViolet[0] * .28f, accentViolet[1] * .14f, accentViolet[2] * .5f, 1.f);
                style.Colors[ImGuiCol_TableBorderStrong] = ImVec4(accentViolet[0] * .76f, accentViolet[1] * .35f, accentViolet[2], .80f);
                style.Colors[ImGuiCol_TableBorderLight] = ImVec4(accentViolet[0] * .42f, accentViolet[1] * .21f, accentViolet[2] * .76f, .50f);
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            ImGui::TextColored(ImVec4(0.75f, 0.60f, 1.00f, 1.f), "Corner Rounding");
            ImGui::Spacing();
            ImGui::SliderFloat("Window Rounding", &style.WindowRounding, 0.f, 20.f, "%.0f px");
            ImGui::SliderFloat("Frame Rounding", &style.FrameRounding, 0.f, 12.f, "%.0f px");
            ImGui::SliderFloat("Child Rounding", &style.ChildRounding, 0.f, 16.f, "%.0f px");
            ImGui::SliderFloat("Popup Rounding", &style.PopupRounding, 0.f, 16.f, "%.0f px");
            ImGui::SliderFloat("Scrollbar Rounding", &style.ScrollbarRounding, 0.f, 12.f, "%.0f px");
            ImGui::SliderFloat("Tab Rounding", &style.TabRounding, 0.f, 12.f, "%.0f px");

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            ImGui::TextColored(ImVec4(0.75f, 0.60f, 1.00f, 1.f), "Spacing & Padding");
            ImGui::Spacing();
            ImGui::SliderFloat2("Item Spacing", (float*)&style.ItemSpacing, 0.f, 20.f, "%.0f");
            ImGui::SliderFloat2("Frame Padding", (float*)&style.FramePadding, 0.f, 16.f, "%.0f");

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            if (ImGui::Button("Reset ALL Theme to Default", ImVec2(240.f, 0.f))) {
                ImGui::StyleColorsDark();
                ImGuiStyle& s = ImGui::GetStyle();
                s.WindowRounding = 10.f; s.ChildRounding = 8.f;
                s.FrameRounding = 6.f;  s.PopupRounding = 8.f;
                s.ScrollbarRounding = 6.f;  s.TabRounding = 6.f;
                s.ItemSpacing = ImVec2(10.f, 6.f);
                s.FramePadding = ImVec2(8.f, 4.f);
                colorBase[0] = 0.42f; colorBase[1] = 0.14f; colorBase[2] = 0.82f; colorBase[3] = 1.0f;
                colorHighlight[0] = 0.10f; colorHighlight[1] = 0.88f;
                colorHighlight[2] = 0.88f; colorHighlight[3] = 1.0f;
            }

            ImGui::EndChild();
        }

        // ──────────────────────────────────────────────────────────
        // TAB 5 – NEW DATA FROM TEXT
        // ──────────────────────────────────────────────────────────
        else if (selectedTab == 5)
        {
            ImGui::BeginChild("##text_input_tab", ImVec2(0, 0), false,
                ImGuiWindowFlags_AlwaysVerticalScrollbar);

            ImGui::Spacing();
            ImGui::TextColored(ImVec4(0.72f, 0.35f, 1.00f, 1.f),
                "NEW DATA FROM TEXT");
            ImGui::Separator();
            ImGui::Spacing();

            ImGui::TextWrapped(
                "Paste raw CSV rows below.\n"
                "If a header row is present it will be used automatically.\n"
                "If no header is detected, the current dataset's column schema is applied.\n"
                "Click \"Load from Text\" to replace the current dataset, "
                "or \"Append to Dataset\" to add rows.");

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            static char textInputBuffer[131072] = "";
            ImGui::Text("Paste CSV rows:");
            ImGui::InputTextMultiline("##text_input_area",
                textInputBuffer, IM_ARRAYSIZE(textInputBuffer),
                ImVec2(-1.f, 300.f),
                ImGuiInputTextFlags_AllowTabInput);

            ImGui::Spacing();

            // Row count preview
            {
                int lineCount = 0;
                for (char* p = textInputBuffer; *p; ++p)
                    if (*p == '\n') ++lineCount;
                if (textInputBuffer[0] != '\0') ++lineCount;
                ImGui::TextDisabled(
                    "Lines detected: %d (each non-empty line = 1 respondent)",
                    lineCount);
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            bool doLoad = ImGui::Button("Load from Text", ImVec2(180.f, 0.f));
            ImGui::SameLine(0.f, 16.f);
            bool doClear = ImGui::Button("Clear Text Area", ImVec2(140.f, 0.f));

            // Shared parse-and-load helper
            auto ParseAndLoad = [&](bool append) -> bool
                {
                    if (textInputBuffer[0] == '\0') {
                        ImGui::SetClipboardText("Text area is empty.");
                        openPopup_ParseError = true;
                        return false;
                    }

                    std::filesystem::path tmpPath =
                        std::filesystem::temp_directory_path() / "statix_textinput_data.csv";

                    std::string writeErr;
                    if (!WritePasteToTemp(textInputBuffer, tmpPath, dataManager, writeErr)) {
                        ImGui::SetClipboardText(writeErr.c_str());
                        std::filesystem::remove(tmpPath);
                        openPopup_ParseError = true;
                        return false;
                    }

                    Statix::Table rawTable;
                    std::string   parseError;
                    if (!Statix::FileImporter::LoadFile(tmpPath.string(), rawTable, parseError)) {
                        ImGui::SetClipboardText(parseError.c_str());
                        std::filesystem::remove(tmpPath);
                        openPopup_ParseError = true;
                        return false;
                    }

                    std::string loadError;
                    bool ok = false;
                    if (append && dataLoaded)
                        ok = dataManager.AppendTable(rawTable, loadError);
                    else
                        ok = dataManager.LoadTable(rawTable, loadError);

                    std::filesystem::remove(tmpPath);   // B-12

                    if (!ok) {
                        ImGui::SetClipboardText(loadError.c_str());
                        openPopup_DataValidationError = true;
                        return false;
                    }

                    metricNames = dataManager.GetActiveMetricNames();
                    metricComboIdx = 0;
                    xMetricIdx = 0;
                    yMetricIdx = (metricNames.size() > 1) ? 1 : 0;
                    dataLoaded = true;
                    RebuildCache();

                    if (!metricNames.empty()) {
                        auto vec = dataManager.GetMetricColumn(metricNames[0]);
                        chartRenderer.update_geometry(vec, hoverDetector.progress(),
                            colorBase, colorHighlight);
                    }

                    lastLoadedInfo = (append ? "Appended rows. Total: " : "Loaded ")
                        + std::to_string(dataManager.RowCount())
                        + " respondents from text input.";
                    openPopup_DataLoaded = true;
                    return true;
                };

            if (doLoad)  ParseAndLoad(false);
            if (doClear) std::memset(textInputBuffer, 0, sizeof(textInputBuffer));

            ImGui::Spacing();

            if (dataLoaded) {
                ImGui::TextColored(ImVec4(0.55f, 0.45f, 0.75f, 1.f),
                    "Current dataset: %zu respondents  |  Mode: %s",
                    dataManager.RowCount(),
                    dataManager.IsSociologyMode() ? "Sociology" : "Generic");
                ImGui::Spacing();
                if (ImGui::Button("Append to Current Dataset", ImVec2(220.f, 0.f)))
                    ParseAndLoad(true);
                ImGui::SameLine(0.f, 16.f);
                ImGui::TextDisabled("(adds rows without discarding existing data)");
            }
            else {
                ImGui::TextColored(ImVec4(0.55f, 0.45f, 0.75f, 1.f),
                    "No dataset loaded yet — \"Load from Text\" will create one.");
            }

            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();

            // G-04: Format reference derived from current schema
            ImGui::TextColored(ImVec4(0.72f, 0.35f, 1.00f, 1.f),
                "FORMAT REFERENCE");
            ImGui::Spacing();

            ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.10f, 0.07f, 0.20f, 1.f));
            ImGui::BeginChild("##format_ref", ImVec2(0.f, 80.f), true);

            if (dataLoaded) {
                // G-04: show actual column names from the loaded schema
                const auto cols = dataManager.GetColumnNames();
                std::string header;
                for (size_t i = 0; i < cols.size(); ++i) {
                    if (i) header += ", ";
                    header += cols[i];
                }
                ImGui::TextDisabled("Columns: %s", header.c_str());
                ImGui::Spacing();
                ImGui::TextDisabled("Example row (fill with your values):");

                // Build a sample row of placeholder values
                std::string sample;
                const auto& demoCols = dataManager.GetSchema().demographicCols;
                const auto& likertCols = dataManager.GetSchema().likertCols;
                for (size_t i = 0; i < cols.size(); ++i) {
                    if (i) sample += ",";
                    bool isLikert = std::find(likertCols.begin(), likertCols.end(), cols[i])
                        != likertCols.end();
                    sample += isLikert ? "3" : "value";
                }
                ImGui::TextDisabled("%s", sample.c_str());
            }
            else {
                ImGui::TextDisabled(
                    "Load a dataset first to see the expected column format.");
                ImGui::TextDisabled(
                    "Columns matching Q<n>, Item<n>, Scale<n> are treated as metrics.");
            }

            ImGui::EndChild();
            ImGui::PopStyleColor();

            ImGui::EndChild();
        }

        //----------------------------------------------------------
        // 9  OpenGL background clear (B-31: no chartRenderer.draw())
        //----------------------------------------------------------
        glViewport(sidebarPixelWidth, 0, fbW - sidebarPixelWidth, fbH);
        ImVec4 bg = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
        glClearColor(bg.x, bg.y, bg.z, bg.w);
        glClear(GL_COLOR_BUFFER_BIT);

        glViewport(0, 0, fbW, fbH);
        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        window.swap_buffers();
    }

    // Cleanup
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();

    return 0;
}