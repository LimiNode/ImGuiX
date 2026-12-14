#include <imguix/widgets/plot/compact_metrics.hpp>

#include <imgui.h>
#include <imgui_internal.h>
#ifdef IMGUIX_ENABLE_IMPLOT
#include <implot.h>
#include <implot_internal.h>
#endif

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

    void require(bool condition, const char* message) {
        if (!condition) throw std::runtime_error(message);
    }

    struct Frame {
        ImVec2 first_row{};
        ImVec2 clear{};
        ImVec2 toggle{};
        ImRect sources;
#ifdef IMGUIX_ENABLE_IMPLOT
        ImPlotPlot* values = nullptr;
        ImPlotPlot* empty = nullptr;
#endif
    };

} // namespace

int main() {
    namespace W = ImGuiX::Widgets;
    auto* context = ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1160, 800);
    io.Fonts->AddFontDefault();
    unsigned char* pixels = nullptr;
    int width = 0, height = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
#ifdef IMGUIX_ENABLE_IMPLOT
    auto* plots = ImPlot::CreateContext();
#endif
    W::CompactMetricsState state;
    W::CompactMetricsConfig config;
    W::CompactMetricsState sibling;
    W::CompactMetricsConfig sibling_config;
    sibling_config.id = "sibling";
    sibling_config.title = "Ratio";
    sibling_config.unit = "%";
    sibling_config.range = std::make_pair(0.0, 100.0);
    sibling.is_source_panel_open = false;
    config.unit = "units";
    config.max_rows = 2;
    std::vector<W::MetricBar> data{
        {"a", "Repeat", -10.0, "One", "-10 units", "Below zero"},
        {"b", "Repeat", 2.0, "Two", "+2 units", {}},
        {"c", "Missing", std::nullopt, {}, {}, {}},
        {"d", "Invalid", std::numeric_limits<double>::quiet_NaN(), {}, {}, {}},
    };
    const auto frame = [&]() {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("Compact metrics", nullptr, ImGuiWindowFlags_NoDecoration);
        Frame result;
        result.toggle = ImGui::GetCursorScreenPos();
        result.toggle.x += 8;
        result.toggle.y += ImGui::GetFrameHeight() * 0.5f;
        W::MetricsPlot(data, state, config);
        for (auto* child : context->Windows) {
            if (child->LastFrameActive != ImGui::GetFrameCount() ||
                std::string(child->Name).find("/metric_sources_") == std::string::npos) continue;
            const auto start = child->WorkRect.Min;
            result.sources = child->Rect();
            const auto& style = ImGui::GetStyle();
            result.first_row = ImVec2(start.x + 12, start.y + ImGui::GetFrameHeightWithSpacing() +
                                       0.5f * ImGui::GetTextLineHeight());
            result.clear = ImVec2(start.x + ImGui::CalcTextSize(config.all.c_str()).x +
                                   2 * style.FramePadding.x + style.ItemSpacing.x + 5,
                                   start.y + ImGui::GetFrameHeight() * 0.5f);
        }
#ifdef IMGUIX_ENABLE_IMPLOT
        ImGui::PushID(config.id);
        result.values = plots->Plots.GetByKey(ImGui::GetID("##values"));
        result.empty = plots->Plots.GetByKey(ImGui::GetID("##empty"));
        ImGui::PopID();
#endif
        W::MetricsPlot({{"a", "Repeat", 20.0, {}, "20%", {}}}, sibling, sibling_config);
        ImGui::End();
        ImGui::Render();
        require(ImGui::GetDrawData()->TotalVtxCount > 0, "Exercise real draw data");
        return result;
    };
    const auto click = [&](ImVec2 point) {
        io.AddMousePosEvent(point.x, point.y);
        frame();
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        frame();
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        frame();
        return frame();
    };
    frame();
    const auto initial = frame();
    require(state.selected_source_ids.size() == data.size() && initial.sources.GetWidth() > 0,
            "The first frame must select every ID, including sources without observations");
#ifdef IMGUIX_ENABLE_IMPLOT
    require(initial.values && initial.values->Items.GetLegendCount() == 2,
            "Equal labels must remain independent; missing and invalid observations are not zero");
    const auto& axes = initial.values->Axes;
    require(axes[ImAxis_Y1].Range.Min <= -10 && axes[ImAxis_Y1].Range.Max >= 2,
            "Fit both sides of zero");
    require(initial.sources.Max.x < initial.values->FrameRect.Min.x, "Wide layout must reserve space for bars");
    const float expanded = initial.values->FrameRect.GetWidth();
    const auto canvas = initial.values->PlotRect;
    click(ImVec2(canvas.Min.x + (0.65f / 4.3f) * canvas.GetWidth(), canvas.GetCenter().y));
    require(state.chosen_group_id == "a", "Bar drilldown must use the source ID, not its label");
#endif
    click(initial.first_row);
    require(state.selected_source_ids == std::vector<std::string>{"b", "c", "d"} &&
            state.chosen_group_id.empty(), "Clicking an actual row must deselect only its own ID");
    std::reverse(data.begin(), data.end());
    state.show_annotations = state.show_legend = true;
    const auto collapsed = click(initial.toggle);
    require(!state.is_source_panel_open && collapsed.sources.GetWidth() == 0 &&
            state.selected_source_ids.front() == "b", "Reordering and collapsing must preserve selection");
#ifdef IMGUIX_ENABLE_IMPLOT
    require(collapsed.values->FrameRect.GetWidth() > expanded, "Collapse must give space back to the chart");
    collapsed.values->Axes[ImAxis_X1].SetRange(-0.2, 1.2);
#endif
    config.is_available = false;
    const auto outage = frame();
    require(state.selected_source_ids.size() == 3, "An outage is not an authoritative empty source list");
#ifdef IMGUIX_ENABLE_IMPLOT
    require(outage.empty && outage.empty->Items.GetLegendCount() == 0 &&
            (outage.empty->Axes[ImAxis_Y1].Flags & ImPlotAxisFlags_NoTickLabels),
            "An outage must show an undecorated empty plot, not stale bars");
#endif
    config.is_available = true;
    const auto restored = frame();
#ifdef IMGUIX_ENABLE_IMPLOT
    require(restored.values->Axes[ImAxis_X1].Range.Min == -0.2 &&
            restored.values->Axes[ImAxis_X1].Range.Max == 1.2, "An outage must not reset user zoom");
#endif
    io.DisplaySize.x = 400;
    const auto narrow = click(collapsed.toggle);
#ifdef IMGUIX_ENABLE_IMPLOT
    require(narrow.sources.Max.y < narrow.values->FrameRect.Min.y && narrow.values->FrameRect.Max.x < 400,
            "Narrow layouts must stack the bounded list above a full-width plot");
#endif
    click(narrow.clear);
    frame();
    require(state.is_source_selection_initialized && state.selected_source_ids.empty(),
            "Clear must remain empty across frames");
#ifdef IMGUIX_ENABLE_IMPLOT
    const auto blank = frame();
    io.AddMousePosEvent(blank.first_row.x, blank.first_row.y);
    frame();
    io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    frame();
    io.AddMousePosEvent(blank.first_row.x + 30, blank.first_row.y);
    frame();
    const auto drop = blank.empty->PlotRect.GetCenter();
    io.AddMousePosEvent(drop.x, drop.y);
    frame();
    io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    frame();
    frame();
    require(state.selected_source_ids == std::vector<std::string>{"d"},
            "Dragging onto the empty canvas must select the exact row even if it has no value");
    click(narrow.clear);
#endif
    require(sibling.selected_source_ids == std::vector<std::string>{"a"} && !sibling.is_source_panel_open,
            "Two plots sharing a series name and ID must not share state");
    config.show_selector = false;
    const auto fixed = frame();
    require(fixed.sources.GetWidth() == 0 && state.selected_source_ids.empty(),
            "Fixed plots must not overwrite remembered choices");
#ifdef IMGUIX_ENABLE_IMPLOT
    require(fixed.values->Items.GetLegendCount() == 2, "Fixed plot must submit all observed sources");
    ImPlot::DestroyContext(plots);
#endif
    ImGui::DestroyContext(context);
    return 0;
}
