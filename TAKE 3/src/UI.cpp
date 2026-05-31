    #include "UI.h"
    #include "imgui.h"
    #include <cstdlib>
    #include <cmath>
    #include <cstring>
    #include <algorithm>
    #include "imgui_internal.h"

    namespace Statix {
    namespace UI {

    int g_chartType = 0;

    const char* chartTypeNames[] = { "Bar Chart", "Pie Chart", "Scatter Plot", "Histogram" };
    const int   chartTypeCount = IM_ARRAYSIZE(chartTypeNames);

    // ====================================================================
    // Sidebar
    // ====================================================================
    int draw_sidebar(int& selectedMenu, int winHeight)
    {
    const int sidebarWidth = 240;
    ImGuiStyle& style = ImGui::GetStyle();
    float  prevRounding = style.WindowRounding;
    float  prevBorderSize = style.WindowBorderSize;
    ImVec2 prevPadding = style.WindowPadding;
    style.WindowRounding = 0.f;
    style.WindowBorderSize = 1.f;
    style.WindowPadding = ImVec2(16.f, 20.f);

    ImGui::SetNextWindowPos(ImVec2(0.f, 0.f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2((float)sidebarWidth, (float)winHeight), ImGuiCond_Always);
    ImGui::Begin("BrandSidebar", nullptr,
    ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
    ImGuiWindowFlags_NoBringToFrontOnFocus);

    // Brand header
    ImGui::Spacing();
    ImGui::TextUnformatted("STATIX ENGINE");
    ImGui::TextDisabled("v1.0.4 Developer Build");
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing(); ImGui::Spacing();

    // Nav button helper
    auto NavButton = [&](const char* icon, const char* label, int idx)
    {
    bool active = (selectedMenu == idx);
    if (!active)
    ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0.f, 0.f, 0.f, 0.f));
    else
    ImGui::PushStyleColor(ImGuiCol_Header, style.Colors[ImGuiCol_Header]);
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, style.Colors[ImGuiCol_HeaderHovered]);
    ImGui::PushStyleColor(ImGuiCol_HeaderActive, style.Colors[ImGuiCol_HeaderActive]);

    char buf[64];
    std::snprintf(buf, sizeof(buf), "%s  %s", icon, label);
    if (ImGui::Selectable(buf, active, 0, ImVec2(0.f, 34.f)))
    selectedMenu = idx;

    ImGui::PopStyleColor(3);
    ImGui::Spacing();
    };

    // Nav items — indices must match selectedTab cases in main.cpp
    NavButton("[#]", "Dashboard", 0);
    NavButton("[^]", "Charts", 1);
    NavButton("[*]", "Analytics", 2);
    NavButton("[~]", "Schema Editor", 3);  // NEW
    NavButton("[T]", "Theme Settings", 4);
    NavButton("[+]", "New Data from Text", 5);

    // Footer
    ImGui::Spacing(); ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    ImGui::TextDisabled("SYSTEM PROFILE");
    ImGui::Text("Core: OpenGL 3.3");
    ImGui::Text("Driver: Core Profile");

    ImGui::End();

    style.WindowRounding = prevRounding;
    style.WindowBorderSize = prevBorderSize;
    style.WindowPadding = prevPadding;
    return sidebarWidth;
    }

    // ====================================================================
    // Overlay HUD
    // ====================================================================
    void draw_hud(const char* columnName, int dataCount,
    float mean, float median, float stdDev, int sidebarWidth)
    {
    ImGui::SetNextWindowPos(ImVec2((float)sidebarWidth + 20.f, 20.f), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.65f);
    ImGui::Begin("Overlay HUD", nullptr,
    ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
    ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings);
    ImGui::TextUnformatted("DATA METRICS MONITOR");
    ImGui::Separator();
    ImGui::Text("Column:         %s", columnName);
    ImGui::Text("Data Nodes:     %d students", dataCount);
    ImGui::Text("Mean (Average): %.3f", mean);
    ImGui::Text("Median:         %.3f", median);
    ImGui::Text("Std Dev:        %.3f", stdDev);
    ImGui::End();
    }

    // ====================================================================
    // Pie chart
    // ====================================================================
    void render_pie_chart(const std::vector<float>& values,
    const std::vector<std::string>& /*labels*/)
    {
    if (values.empty()) return;

    struct Bin { const char* label; float lo; float hi; ImU32 color; int count; float sum; };
    Bin bins[4] = {
    { "Low (1.0-2.5)",      1.f,   2.5f,  IM_COL32(220, 80,  80, 255), 0, 0.f },
    { "Medium (2.5-3.5)",   2.5f,  3.5f,  IM_COL32(220,180,  50, 255), 0, 0.f },
    { "High (3.5-4.25)",    3.5f,  4.25f, IM_COL32(60,180, 100, 255), 0, 0.f },
    { "Very High (4.25-5)", 4.25f, 5.01f, IM_COL32(80,140, 220, 255), 0, 0.f },
    };
    for (float v : values)
    for (auto& b : bins)
    if (v >= b.lo && v < b.hi) { ++b.count; b.sum += v; break; }

    float total = (float)values.size();
    if (total <= 0.f) return;

    static float explodeProgress[4] = {};
    const  float kExplodeSpeed = 6.f;
    const  float kExplodeDist = 18.f;
    float        dt = ImGui::GetIO().DeltaTime;

    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4.f);
    {
    const char* title = "Score Distribution (Respondent Groups)";
    float tw = ImGui::CalcTextSize(title).x;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() +
    (ImGui::GetContentRegionAvail().x - tw) * 0.5f);
    ImGui::TextUnformatted(title);
    }
    ImGui::Spacing();

    ImDrawList* draw = ImGui::GetWindowDrawList();
    float       avail = ImGui::GetContentRegionAvail().x;
    float       radius = std::min(avail * 0.32f, 160.f);

    ImVec2 baseCentre = ImGui::GetCursorScreenPos();
    baseCentre.x += avail * 0.5f;
    baseCentre.y += radius + kExplodeDist + 14.f;

    ImVec2 mousePos = ImGui::GetMousePos();

    // Hit-test (angle-based)
    int hoveredSlice = -1;
    {
    float dx = mousePos.x - baseCentre.x;
    float dy = mousePos.y - baseCentre.y;
    if (sqrtf(dx * dx + dy * dy) <= radius + kExplodeDist)
    {
    float mouseAngle = atan2f(dy, dx);
    float sa = -IM_PI * 0.5f;
    for (int i = 0; i < 4; ++i)
    {
    if (bins[i].count == 0) continue;
    float sweep = (bins[i].count / total) * IM_PI * 2.f;
    float ea = sa + sweep;
    float a = mouseAngle;
    while (a < sa)              a += IM_PI * 2.f;
    while (a > sa + IM_PI * 2.f)  a -= IM_PI * 2.f;
    if (a >= sa && a <= ea)
    {
        float mid = sa + sweep * 0.5f;
        ImVec2 sc(baseCentre.x + cosf(mid) * explodeProgress[i] * kExplodeDist,
            baseCentre.y + sinf(mid) * explodeProgress[i] * kExplodeDist);
        float sdx = mousePos.x - sc.x, sdy = mousePos.y - sc.y;
        if (sdx * sdx + sdy * sdy <= (radius + kExplodeDist) * (radius + kExplodeDist))
            hoveredSlice = i;
    }
    sa = ea;
    }
    }
    }

    // Animate explode
    for (int i = 0; i < 4; ++i) {
    float target = (i == hoveredSlice) ? 1.f : 0.f;
    explodeProgress[i] += (target - explodeProgress[i]) * kExplodeSpeed * dt;
    explodeProgress[i] = std::max(0.f, std::min(1.f, explodeProgress[i]));
    }

    // Draw slices
    {
    float sa = -IM_PI * 0.5f;
    for (int i = 0; i < 4; ++i) {
    if (bins[i].count == 0) continue;
    float sweep = (bins[i].count / total) * IM_PI * 2.f;
    float ea = sa + sweep;
    float mid = sa + sweep * 0.5f;
    ImVec2 c(baseCentre.x + cosf(mid) * explodeProgress[i] * kExplodeDist,
    baseCentre.y + sinf(mid) * explodeProgress[i] * kExplodeDist);

    bool  isH = (i == hoveredSlice);
    ImU32 col = bins[i].color;
    if (isH) {
    int r = std::min(255, (int)(((col >> 0) & 0xFF) * 1.15f));
    int g = std::min(255, (int)(((col >> 8) & 0xFF) * 1.15f));
    int b = std::min(255, (int)(((col >> 16) & 0xFF) * 1.15f));
    col = IM_COL32(r, g, b, 255);
    }

    draw->PathLineTo(c);
    draw->PathArcTo(c, radius, sa, ea, 60);
    draw->PathFillConvex(col);

    draw->PathLineTo(c);
    draw->PathArcTo(c, radius, sa, ea, 60);
    draw->PathStroke(IM_COL32(30, 30, 30, 200), false, isH ? 3.f : 1.5f);

    // Percentage label
    {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%.0f%%", 100.f * bins[i].count / total);
    ImVec2 lsz = ImGui::CalcTextSize(buf);
    float  lr = radius * 0.60f;
    draw->AddText(ImVec2(c.x + cosf(mid) * lr - lsz.x * .5f,
        c.y + sinf(mid) * lr - lsz.y * .5f),
        IM_COL32(255, 255, 255, 240), buf);
    }
    // Count label
    {
    char buf[8];
    std::snprintf(buf, sizeof(buf), "n=%d", bins[i].count);
    ImVec2 lsz = ImGui::CalcTextSize(buf);
    float  lr = radius * 0.82f;
    draw->AddText(ImVec2(c.x + cosf(mid) * lr - lsz.x * .5f,
        c.y + sinf(mid) * lr - lsz.y * .5f),
        IM_COL32(255, 255, 255, 170), buf);
    }
    sa = ea;
    }
    }

    ImGui::Dummy(ImVec2(avail, (radius + kExplodeDist) * 2.f + 20.f));

    if (hoveredSlice >= 0 && bins[hoveredSlice].count > 0) {
    float pct = 100.f * bins[hoveredSlice].count / total;
    float avg = bins[hoveredSlice].sum / bins[hoveredSlice].count;
    ImGui::SetTooltip("%s\nn = %d  (%.1f%%)\nAvg score: %.2f",
    bins[hoveredSlice].label, bins[hoveredSlice].count, pct, avg);
    }

    // Legend
    ImGui::Separator(); ImGui::Spacing();
    ImGui::TextUnformatted("LEGEND");
    ImGui::Spacing();
    for (int i = 0; i < 4; ++i) {
    ImU32  u32 = bins[i].color;
    ImVec4 cf(((u32 >> 0) & 0xFF) / 255.f, ((u32 >> 8) & 0xFF) / 255.f,
    ((u32 >> 16) & 0xFF) / 255.f, 1.f);
    ImVec2 swP = ImGui::GetCursorScreenPos(); swP.y += 3.f;
    draw->AddRectFilled(swP, ImVec2(swP.x + 14.f, swP.y + 14.f), u32, 3.f);
    ImGui::Dummy(ImVec2(14.f, 14.f)); ImGui::SameLine(0.f, 8.f);
    ImGui::TextColored(cf, "%s   n=%d  (%.1f%%)",
    bins[i].label, bins[i].count, 100.f * bins[i].count / total);
    }
    }

    // ====================================================================
    // Scatter plot
    // ====================================================================
    void render_scatter_plot(const std::vector<float>& xVals,
    const std::vector<float>& yVals)
    {
    if (xVals.size() != yVals.size() || xVals.empty()) return;

    ImGui::Spacing();
    {
    const char* title = "Scatter Plot";
    float tw = ImGui::CalcTextSize(title).x;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() +
    (ImGui::GetContentRegionAvail().x - tw) * 0.5f);
    ImGui::TextUnformatted(title);
    }
    ImGui::Spacing();

    const float availW = ImGui::GetContentRegionAvail().x;
    const float yTitleW = 14.f, yLabelW = 46.f;
    const float xLabelH = 36.f, plotH = 220.f;
    const float plotX = ImGui::GetCursorScreenPos().x + yTitleW + yLabelW;
    const float plotY = ImGui::GetCursorScreenPos().y;
    const float plotW = availW - yTitleW - yLabelW;

    float minX = *std::min_element(xVals.begin(), xVals.end());
    float maxX = *std::max_element(xVals.begin(), xVals.end());
    float minY = *std::min_element(yVals.begin(), yVals.end());
    float maxY = *std::max_element(yVals.begin(), yVals.end());
    if (maxX - minX < 1e-5f) { minX -= .5f; maxX += .5f; }
    if (maxY - minY < 1e-5f) { minY -= .5f; maxY += .5f; }

    ImVec2      origin(plotX, plotY);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImVec2      mouse = ImGui::GetMousePos();
    ImGuiStyle& st = ImGui::GetStyle();

    {
    ImVec4 fb = st.Colors[ImGuiCol_FrameBg];
    draw->AddRectFilled(origin, ImVec2(plotX + plotW, plotY + plotH),
    ImGui::ColorConvertFloat4ToU32(fb));
    }
    draw->AddRect(origin, ImVec2(plotX + plotW, plotY + plotH),
    IM_COL32(120, 120, 120, 160));

    const ImU32 colAxis = IM_COL32(180, 180, 180, 200);
    const ImU32 colTick = IM_COL32(200, 200, 200, 200);
    const ImU32 colGrid = IM_COL32(180, 180, 180, 28);
    const float pad = 12.f;

    auto toPixel = [&](float x, float y) -> ImVec2 {
    float px = plotX + pad + (x - minX) / (maxX - minX) * (plotW - pad * 2.f);
    float py = plotY + (plotH - pad) - (y - minY) / (maxY - minY) * (plotH - pad * 2.f);
    return ImVec2(px, py);
    };

    for (int i = 0; i <= 4; ++i) {
    float t = (float)i / 4;
    float py = plotY + (plotH - pad) - t * (plotH - pad * 2.f);
    draw->AddLine(ImVec2(plotX, py), ImVec2(plotX + plotW, py), colGrid, 1.f);
    draw->AddLine(ImVec2(plotX - 5.f, py), ImVec2(plotX, py), colAxis, 1.5f);
    char buf[24]; std::snprintf(buf, sizeof(buf), "%.1f", minY + t * (maxY - minY));
    ImVec2 tsz = ImGui::CalcTextSize(buf);
    draw->AddText(ImVec2(plotX - 8.f - tsz.x, py - tsz.y * .5f), colTick, buf);
    }
    for (int i = 0; i <= 4; ++i) {
    float t = (float)i / 4;
    float px = plotX + pad + t * (plotW - pad * 2.f);
    draw->AddLine(ImVec2(px, plotY), ImVec2(px, plotY + plotH), colGrid, 1.f);
    draw->AddLine(ImVec2(px, plotY + plotH), ImVec2(px, plotY + plotH + 5.f), colAxis, 1.5f);
    char buf[24]; std::snprintf(buf, sizeof(buf), "%.1f", minX + t * (maxX - minX));
    ImVec2 tsz = ImGui::CalcTextSize(buf);
    draw->AddText(ImVec2(px - tsz.x * .5f, plotY + plotH + 7.f), colTick, buf);
    }
    draw->AddLine(ImVec2(plotX, plotY), ImVec2(plotX, plotY + plotH), colAxis, 2.f);
    draw->AddLine(ImVec2(plotX, plotY + plotH), ImVec2(plotX + plotW, plotY + plotH), colAxis, 2.f);

    // Y-axis title
    {
    const char* yt = "Y Value"; const float chH = ImGui::GetTextLineHeight();
    int len = (int)std::strlen(yt); float sy = plotY + plotH * .5f - chH * len * .5f;
    for (int ci = 0; ci < len; ++ci) {
    char ch[2] = { yt[ci],'\0' }; float chW = ImGui::CalcTextSize(ch).x;
    draw->AddText(ImVec2(origin.x - yTitleW - yLabelW + 2.f + (yTitleW - chW) * .5f, sy + ci * chH), colTick, ch);
    }
    }
    // X-axis title
    {
    const char* xt = "X Value"; ImVec2 tsz = ImGui::CalcTextSize(xt);
    draw->AddText(ImVec2(plotX + plotW * .5f - tsz.x * .5f, plotY + plotH + xLabelH - tsz.y), colTick, xt);
    }

    ImU32 colDot = ImGui::ColorConvertFloat4ToU32(st.Colors[ImGuiCol_PlotLines]);
    ImU32 colDotHL = ImGui::ColorConvertFloat4ToU32(st.Colors[ImGuiCol_PlotLinesHovered]);
    int hoveredPoint = -1;
    for (size_t i = 0; i < xVals.size(); ++i) {
    ImVec2 p = toPixel(xVals[i], yVals[i]);
    float dx = mouse.x - p.x, dy = mouse.y - p.y;
    bool  isH = (dx * dx + dy * dy) < 36.f;
    draw->AddCircleFilled(p, isH ? 7.f : 5.f, isH ? colDotHL : colDot);
    draw->AddCircle(p, isH ? 7.f : 5.f, IM_COL32(255, 255, 255, 80), 16, 1.f);
    if (isH) hoveredPoint = (int)i;
    }

    ImGui::Dummy(ImVec2(availW, plotH + xLabelH + 8.f));
    ImGui::TextDisabled("n = %d data points", (int)xVals.size());
    if (hoveredPoint >= 0)
    ImGui::SetTooltip("Respondent %d\nX: %.2f\nY: %.2f",
    hoveredPoint + 1, xVals[hoveredPoint], yVals[hoveredPoint]);
    }

    // ====================================================================
    // Histogram
    // ====================================================================
    void render_histogram(const std::vector<float>& values, int bins)
    {
    if (values.empty() || bins <= 0) return;

    float minV = *std::min_element(values.begin(), values.end());
    float maxV = *std::max_element(values.begin(), values.end());
    std::vector<float> hist(bins, 0.f);
    float range = maxV - minV;
    if (range <= 1e-6f) { hist[bins / 2] = (float)values.size(); minV -= .5f; maxV += .5f; range = maxV - minV; }
    else for (float v : values) {
    int idx = (int)((v - minV) / range * (bins - 1));
    hist[std::max(0, std::min(idx, bins - 1))] += 1.f;
    }
    float maxHist = *std::max_element(hist.begin(), hist.end());
    if (maxHist <= 0.f) return;

    ImGui::Spacing();
    {
    const char* title = "Frequency Distribution (Histogram)";
    float tw = ImGui::CalcTextSize(title).x;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (ImGui::GetContentRegionAvail().x - tw) * .5f);
    ImGui::TextUnformatted(title);
    }
    ImGui::Spacing();

    const float availW = ImGui::GetContentRegionAvail().x;
    const float yTitleW = 14.f, yLabelW = 46.f, xLabelH = 36.f, plotH = 180.f, barPad = 2.f;
    ImVec2 origin = ImGui::GetCursorScreenPos();
    const float plotX = origin.x + yTitleW + yLabelW;
    const float plotY = origin.y;
    const float plotW = availW - yTitleW - yLabelW;

    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImVec2      mouse = ImGui::GetMousePos();
    ImGuiStyle& st = ImGui::GetStyle();

    ImU32 colBar = ImGui::ColorConvertFloat4ToU32(st.Colors[ImGuiCol_PlotHistogram]);
    ImU32 colBarHL = ImGui::ColorConvertFloat4ToU32(st.Colors[ImGuiCol_PlotHistogramHovered]);
    const ImU32 colAxis = IM_COL32(180, 180, 180, 200);
    const ImU32 colTick = IM_COL32(200, 200, 200, 200);
    const ImU32 colGrid = IM_COL32(180, 180, 180, 28);
    const ImU32 colVal = IM_COL32(220, 220, 220, 220);

    {
    ImVec4 fb = st.Colors[ImGuiCol_FrameBg];
    draw->AddRectFilled(ImVec2(plotX, plotY), ImVec2(plotX + plotW, plotY + plotH),
    ImGui::ColorConvertFloat4ToU32(fb));
    }

    for (int i = 0; i <= 4; ++i) {
    float t = (float)i / 4, py = plotY + plotH - t * plotH;
    draw->AddLine(ImVec2(plotX, py), ImVec2(plotX + plotW, py), colGrid, 1.f);
    draw->AddLine(ImVec2(plotX - 5.f, py), ImVec2(plotX, py), colAxis, 1.5f);
    char buf[24]; std::snprintf(buf, sizeof(buf), "%.0f", t * maxHist);
    ImVec2 tsz = ImGui::CalcTextSize(buf);
    draw->AddText(ImVec2(plotX - 8.f - tsz.x, py - tsz.y * .5f), colTick, buf);
    }
    draw->AddLine(ImVec2(plotX, plotY), ImVec2(plotX, plotY + plotH), colAxis, 2.f);
    draw->AddLine(ImVec2(plotX, plotY + plotH), ImVec2(plotX + plotW, plotY + plotH), colAxis, 2.f);

    // Y-axis title
    {
    const char* yt = "Frequency"; const float chH = ImGui::GetTextLineHeight();
    int len = (int)std::strlen(yt); float sy = plotY + plotH * .5f - chH * len * .5f;
    for (int ci = 0; ci < len; ++ci) {
    char ch[2] = { yt[ci],'\0' };
    float chW = ImGui::CalcTextSize(ch).x;
    draw->AddText(ImVec2(origin.x + 2.f + (yTitleW - chW) * .5f, sy + ci * chH), colTick, ch);
    }
    }
    // X-axis title
    {
    const char* xt = "Value Range"; ImVec2 tsz = ImGui::CalcTextSize(xt);
    draw->AddText(ImVec2(plotX + plotW * .5f - tsz.x * .5f, plotY + plotH + xLabelH - tsz.y), colTick, xt);
    }

    float barW = plotW / (float)bins;
    for (int i = 0; i < bins; ++i) {
    float bh = (hist[i] / maxHist) * plotH;
    float x0 = plotX + i * barW + barPad, x1 = plotX + (i + 1) * barW - barPad;
    float y0 = plotY + plotH - bh, y1 = plotY + plotH;
    bool  isH = (mouse.x >= x0 && mouse.x <= x1 && mouse.y >= y0 && mouse.y <= y1);
    draw->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), isH ? colBarHL : colBar, 3.f);
    if (hist[i] > 0.f) {
    char buf[12]; std::snprintf(buf, sizeof(buf), "%.0f", hist[i]);
    ImVec2 tsz = ImGui::CalcTextSize(buf);
    float tx = x0 + (x1 - x0) * .5f - tsz.x * .5f, ty = y0 - tsz.y - 2.f;
    if (ty > plotY) draw->AddText(ImVec2(tx, ty), colVal, buf);
    }
    if (bins <= 12 || i % 2 == 0) {
    float bs = minV + i * (range / (float)bins);
    char buf[16]; std::snprintf(buf, sizeof(buf), "%.1f", bs);
    ImVec2 tsz = ImGui::CalcTextSize(buf);
    draw->AddText(ImVec2(x0 + (x1 - x0) * .5f - tsz.x * .5f, plotY + plotH + 7.f), colTick, buf);
    }
    if (isH) ImGui::SetTooltip("Range: %.2f - %.2f\nCount: %.0f",
    minV + i * (range / (float)bins), minV + (i + 1) * (range / (float)bins), hist[i]);
    }

    ImGui::Dummy(ImVec2(availW, plotH + xLabelH + 8.f));
    ImGui::TextDisabled("n = %d  |  bins = %d  |  range [%.2f, %.2f]",
    (int)values.size(), bins, minV, maxV);
    }

    // ====================================================================
    // Control panel (legacy)
    // ====================================================================
    bool draw_control_panel(int& currentColumnIndex,
    const char** columns, int columnCount,
    float baseColor[4], float highlightColor[4], float fps,
    DataProcessor& processor, BarChartRenderer& chart,
    const std::vector<float>& hoverProgress)
    {
    bool columnChanged = false;
    ImGui::SetNextWindowPos(ImVec2(740.f, 20.f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(264.f, 680.f), ImGuiCond_FirstUseEver);
    ImGui::Begin("Engine Control Panel");
    ImGui::Combo("Chart Type", &g_chartType, chartTypeNames, IM_ARRAYSIZE(chartTypeNames));
    ImGui::Separator(); ImGui::Text("Visual Settings"); ImGui::Separator();
    ImGui::ColorEdit4("Base Color", baseColor);
    ImGui::ColorEdit4("Hover Highlight", highlightColor);
    ImGui::Separator(); ImGui::Text("DATA CONTROLLER:");
    if (ImGui::Combo("Select Column", &currentColumnIndex, columns, columnCount)) {
    auto newData = processor.get_column_values(columns[currentColumnIndex]);
    chart.update_geometry(newData, hoverProgress, baseColor, highlightColor);
    columnChanged = true;
    }
    ImGui::Separator();
    if (ImGui::Button("Add Random Student Entry")) {
    float randAge = (float)(18 + (std::rand() % 15));
    float randHours = (float)(5 + (std::rand() % 25));
    float randGPA = 2.f + (float)(std::rand() % 200) / 100.f;
    processor.add_row({ randAge,randHours,randGPA });
    auto updatedData = processor.get_column_values(columns[currentColumnIndex]);
    chart.update_geometry(updatedData, hoverProgress, baseColor, highlightColor);
    }
    ImGui::Separator(); ImGui::Text("GPU Diagnostics:");
    ImGui::Text("Frame Rate: %.1f FPS", fps);
    ImGui::Text("Frame Time: %.3f ms", 1000.f / fps);
    ImGui::End();
    return columnChanged;
    }

    // ====================================================================
    // Bar tooltip
    // ====================================================================
    void draw_bar_tooltip(int hoveredIndex, const std::vector<float>& values)
    {
    if (hoveredIndex < 0 || hoveredIndex >= (int)values.size()) return;
    ImGui::BeginTooltip();
    ImGui::Text("Respondent %d", hoveredIndex + 1);
    ImGui::Separator();
    ImGui::Text("Val:  %.2f", values[hoveredIndex]);
    ImGui::EndTooltip();
    }

    // ====================================================================
    // Schema Editor (Tab 3)
    // ====================================================================
    void draw_schema_editor(Statix::DataManager& dm)
    {
    ImGui::BeginChild("##schema_editor", ImVec2(0, 0), false,
    ImGuiWindowFlags_AlwaysVerticalScrollbar);
    ImGui::Spacing();
    ImGui::TextUnformatted("SCHEMA EDITOR");
    ImGui::Separator();
    ImGui::Spacing();

    // ── Sociology mode: read-only ─────────────────────────────────
    if (dm.IsSociologyMode())
    {
    ImGui::TextColored(ImVec4(0.4f, 0.9f, 0.5f, 1.f),
    "[Sociology Mode]  Fixed schema.");
    ImGui::Spacing();
    ImGui::TextWrapped(
    "Recognised as the hate-speech sociology survey (Q7-Q21 + Q17r). "
    "Sub-scores are fixed and cannot be edited.");
    ImGui::Spacing();
    ImGui::Separator(); ImGui::Spacing();
    ImGui::TextDisabled("SCORE GROUPS (read-only)");
    ImGui::Spacing();
    static const struct { const char* name; const char* cols; } kG[] = {
    {"Exposure Score",      "Q7, Q8, Q9, Q10"},
    {"Normalization Score", "Q11, Q12, Q13, Q14"},
    {"Platform Attitude",   "Q15, Q16, Q17r (reversed), Q18"},
    {"RealWorld Score",     "Q19, Q20, Q21"},
    {"Total Score",         "All 15 items"},
    };
    if (ImGui::BeginTable("##sg", 2,
    ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
    ImGuiTableFlags_SizingStretchProp))
    {
    ImGui::TableSetupColumn("Group"); ImGui::TableSetupColumn("Columns");
    ImGui::TableHeadersRow();
    for (const auto& g : kG) {
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0); ImGui::TextUnformatted(g.name);
    ImGui::TableSetColumnIndex(1); ImGui::TextUnformatted(g.cols);
    }
    ImGui::EndTable();
    }
    ImGui::EndChild();
    return;
    }

    // ── Generic mode ──────────────────────────────────────────────
    ImGui::TextColored(ImVec4(0.9f, 0.75f, 0.3f, 1.f), "[Generic Mode]");
    ImGui::TextWrapped("Edit the detected schema, then click \"Apply Schema\".");
    ImGui::Spacing();

    const Statix::SurveySchema& schema = dm.GetSchema();
    const auto& likertCols = schema.likertCols;

    // ── Scale range ───────────────────────────────────────────────
    ImGui::TextDisabled("LIKERT SCALE RANGE");
    ImGui::Spacing();
    static int s_min = 1, s_max = 5;
    static bool s_init = false;
    if (!s_init) { s_min = schema.likertMin; s_max = schema.likertMax; s_init = true; }
    ImGui::SetNextItemWidth(80.f); ImGui::InputInt("Min##lmin", &s_min);
    ImGui::SameLine(0.f, 16.f);
    ImGui::SetNextItemWidth(80.f); ImGui::InputInt("Max##lmax", &s_max);
    ImGui::SameLine(0.f, 16.f);
    if (ImGui::Button("Set Range") && s_min < s_max)
    dm.SetLikertRange(s_min, s_max);
    ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

    // ── Column toggles ────────────────────────────────────────────
    ImGui::TextDisabled("DETECTED LIKERT COLUMNS");
    ImGui::TextColored(ImVec4(0.5f, 0.55f, 0.6f, 1.f),
    "Check to include in analysis:");
    ImGui::Spacing();
    int colIdx = 0;
    for (const auto& col : schema.allCols) {
    bool isL = std::find(likertCols.begin(), likertCols.end(), col) != likertCols.end();
    bool checked = isL;
    std::string lbl = col + "##t_" + col;
    if (ImGui::Checkbox(lbl.c_str(), &checked))
    dm.SetLikertColumnActive(col, checked);
    if ((colIdx + 1) % 5 != 0) ImGui::SameLine(0.f, 12.f);
    ++colIdx;
    }
    ImGui::NewLine();
    ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

    // ── Score groups ──────────────────────────────────────────────
    ImGui::TextDisabled("SCORE GROUPS");
    ImGui::TextColored(ImVec4(0.5f, 0.55f, 0.6f, 1.f),
    "Each group becomes one chart metric.");
    ImGui::Spacing();

    const auto& groups = dm.GetScoreGroups();

    static char  s_eName[64] = {};
    static bool  s_eRev = false;
    std::vector<uint8_t> s_eSel;
    static int   s_eIdx = -1;
    static bool  s_openModal = false;

    if (s_eSel.size() != likertCols.size())
    s_eSel.assign(likertCols.size(), false);

    if (!groups.empty() && ImGui::BeginTable("##gt", 4,
    ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
    ImGuiTableFlags_SizingStretchProp))
    {
    ImGui::TableSetupColumn("Name");
    ImGui::TableSetupColumn("Columns");
    ImGui::TableSetupColumn("Rev", ImGuiTableColumnFlags_WidthFixed, 40.f);
    ImGui::TableSetupColumn("##act", ImGuiTableColumnFlags_WidthFixed, 110.f);
    ImGui::TableHeadersRow();
    for (int gi = 0; gi < (int)groups.size(); ++gi) {
    const auto& g = groups[gi];
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::TextUnformatted(g.name.c_str());
    ImGui::TableSetColumnIndex(1);
    std::string cl;
    for (size_t ci = 0; ci < g.columns.size(); ++ci) { if (ci)cl += ", "; cl += g.columns[ci]; }
    ImGui::TextUnformatted(cl.c_str());
    ImGui::TableSetColumnIndex(2);
    ImGui::TextUnformatted(g.reversed ? "Y" : "N");
    ImGui::TableSetColumnIndex(3);
    std::string eid = "Edit##e" + std::to_string(gi);
    std::string did = "Del##d" + std::to_string(gi);
    if (ImGui::SmallButton(eid.c_str())) {
    s_eIdx = gi;
    strncpy_s(s_eName, sizeof(s_eName), g.name.c_str(), _TRUNCATE);
    s_eRev = g.reversed;
    s_eSel.assign(likertCols.size(), false);
    for (size_t ci = 0; ci < likertCols.size(); ++ci)
        if (std::find(g.columns.begin(), g.columns.end(),
            likertCols[ci]) != g.columns.end()) s_eSel[ci] = true;
    s_openModal = true;
    }
    ImGui::SameLine(0.f, 6.f);
    if (ImGui::SmallButton(did.c_str()))
    dm.RemoveScoreGroup((size_t)gi);
    }
    ImGui::EndTable();
    }
    else if (groups.empty())
    ImGui::TextColored(ImVec4(0.8f, 0.4f, 0.4f, 1.f), "No groups defined.");

    ImGui::Spacing();
    if (ImGui::Button("+ Add Group")) {
    s_eIdx = -1; s_eName[0] = '\0'; s_eRev = false;
    s_eSel.assign(likertCols.size(), false);
    s_openModal = true;
    }

    if (s_openModal) { ImGui::OpenPopup("##gmodal"); s_openModal = false; }

    ImGui::SetNextWindowSize(ImVec2(420.f, 0.f), ImGuiCond_Always);
    if (ImGui::BeginPopupModal("##gmodal", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
    ImGui::TextUnformatted(s_eIdx < 0 ? "Add Score Group" : "Edit Score Group");
    ImGui::Separator(); ImGui::Spacing();
    ImGui::Text("Name:"); ImGui::SameLine();
    ImGui::SetNextItemWidth(230.f);
    ImGui::InputText("##gn", s_eName, sizeof(s_eName));
    ImGui::Spacing();
    ImGui::TextUnformatted("Columns:");
    ImGui::Spacing();
    for (size_t ci = 0; ci < likertCols.size(); ++ci) {
    std::string cid = likertCols[ci] + "##gc" + std::to_string(ci);
    bool checked = s_eSel[ci];                          // copy to bool
    if (ImGui::Checkbox(cid.c_str(), &checked))
    s_eSel[ci] = checked;                           // write back
    if ((ci + 1) % 6 != 0) ImGui::SameLine(0.f, 12.f);
    }
    ImGui::NewLine(); ImGui::Spacing();
    ImGui::Checkbox("Reverse-code entire group", &s_eRev);
    ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

    bool ok = s_eName[0] != '\0';
    bool anyCol = false; for (uint8_t b : s_eSel) if (b) { anyCol = true; break; }
    if (!ok) ImGui::TextColored(ImVec4(1.f, .4f, .4f, 1.f), "Enter a name.");
    else if (!anyCol) ImGui::TextColored(ImVec4(1.f, .4f, .4f, 1.f), "Select at least one column.");

    ImGui::BeginDisabled(!ok || !anyCol);
    if (ImGui::Button("Save")) {
    Statix::ScoreGroup ng;
    ng.name = s_eName; ng.reversed = s_eRev;
    for (size_t ci = 0; ci < likertCols.size(); ++ci)
    if (s_eSel[ci]) ng.columns.push_back(likertCols[ci]);
    if (s_eIdx < 0) dm.AddScoreGroup(ng);
    else          dm.UpdateScoreGroup((size_t)s_eIdx, ng);
    ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    ImGui::SameLine(0.f, 12.f);
    if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    }

    ImGui::Spacing(); ImGui::Separator(); ImGui::Spacing();

    // ── Apply Schema ──────────────────────────────────────────────
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.15f, 0.55f, 0.50f, 1.f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.20f, 0.70f, 0.65f, 1.f));
    if (ImGui::Button("Apply Schema", ImVec2(160.f, 32.f)))
    dm.RebuildGroups();
    ImGui::PopStyleColor(2);
    ImGui::SameLine(0.f, 12.f);
    ImGui::TextDisabled("%d group(s)  |  %d Likert col(s)  |  %d respondents",
    (int)groups.size(), (int)likertCols.size(), (int)dm.RowCount());

    ImGui::EndChild();
    }

    } // namespace UI
    } // namespace Statix