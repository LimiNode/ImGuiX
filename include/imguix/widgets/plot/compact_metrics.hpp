#pragma once
#ifndef _IMGUIX_WIDGETS_PLOT_COMPACT_METRICS_HPP_INCLUDED
#define _IMGUIX_WIDGETS_PLOT_COMPACT_METRICS_HPP_INCLUDED

/// \file compact_metrics.hpp
/// \brief Stable-ID categorical overload of MetricsPlot with an optional responsive source list.

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ImGuiX::Widgets {

    /// \brief One source in a single-unit metric. Text is owned, not retained as borrowed views.
    struct MetricBar {
        std::string id;               ///< Stable nonempty identity, unique within this collection.
        std::string label;            ///< Localized category/legend label, not an identifier.
        std::optional<double> value;  ///< Missing and non-finite observations produce no bar.
        std::string source_label;     ///< Optional more descriptive label in the source list.
        std::string value_label;      ///< Optional formatted value including units for annotations/tooltips.
        std::string detail;           ///< Optional extra tooltip line.
    };

    /// \brief Caller-owned state for one compact plot. No data pointers survive a frame.
    struct CompactMetricsState {
        std::vector<std::string> selected_source_ids;   ///< Explicit selection, including an intentional Clear.
        std::string chosen_group_id;                   ///< Last activated category for a detail view.
        bool is_source_selection_initialized = false;  ///< False selects all on first populated frame.
        bool is_source_panel_open = true;              ///< Collapse preserves selection and expands the plot.
        bool show_legend = false;                      ///< Show the native plot legend.
        bool show_annotations = false;                 ///< Label observed values.
        std::optional<std::uint32_t> last_view;         ///< Last observed data signature for fitting.
    };

    /// \brief Compact chart layout and localization for one call.
    struct CompactMetricsConfig {
        const char* id = "CompactMetrics";            ///< Stable widget ID; use distinct scopes for instances.
        std::string title;                            ///< Optional compact heading.
        std::string unit;                             ///< Shared Y-axis unit for these observations.
        std::string sources = "Sources";              ///< Selector toggle.
        std::string all = "All";                      ///< Select every current source.
        std::string clear = "Clear";                  ///< Keep an explicitly empty selection.
        std::string legend = "Legend";                ///< Legend toggle.
        std::string annotations = "Annotations";      ///< Annotation toggle.
        std::string empty_message = "No data";       ///< Empty, unavailable or missing-value explanation.
        std::string no_selection = "No sources selected"; ///< Explanation after Clear.
        std::string disabled_message = "Plot support is disabled."; ///< Without ImPlot.
        std::optional<std::pair<double, double>> range; ///< Initial Y interval; otherwise fit signed values.
        float plot_height = 0.0f;                     ///< Pixels; zero derives a height from the active font.
        float selector_width = 0.0f;                  ///< Pixels when side by side; zero measures labels.
        int max_rows = 8;                             ///< Source rows before a bounded list scrolls.
        bool show_selector = true;                    ///< False shows all sources without changing selection.
        bool is_available = true;                     ///< False hides stale observations, preserving state.
    };

    /// \brief Render compact categorical bars; a click sets chosen_group_id for the caller.
    /// \param data Current observations; names may change or repeat, IDs must be unique.
    /// \param state Persistent choices, owned separately for each instance.
    /// \param config Layout, labels and availability. All strings are used synchronously.
    /// \note When built without ImPlot, selection remains available with a disabled-plot message.
    /// \note Use a new ID/scope for unrelated metrics or units. A temporary outage is not a new scope.
    void MetricsPlot(const std::vector<MetricBar>& data, CompactMetricsState& state,
                     const CompactMetricsConfig& config = {});

#ifdef IMGUIX_DEMO
    /// \brief Compare signed and missing channel readings with and without a source selector.
    inline void DemoCompactMetricsPlot() {
        static CompactMetricsState selectable, fixed;
        const std::vector<MetricBar> readings{
            {"s1", "Intake", -4.5, "Intake (A)", "-4.5 C", "Calibrated"},
            {"s2", "Outlet", 6.1, "Outlet (B)", "+6.1 C", "Calibrated"},
            {"s3", "Backup", std::nullopt, "Backup (C)", {}, "Sensor offline"},
        };
        CompactMetricsConfig config;
        config.title = "Temperature offsets";
        config.unit = "C";
        MetricsPlot(readings, selectable, config);
        config.id = "CompactMetricsFixed";
        config.title = "All channels";
        config.show_selector = false;
        MetricsPlot(readings, fixed, config);
    }
#endif

} // namespace ImGuiX::Widgets

#ifdef IMGUIX_HEADER_ONLY
#include "compact_metrics.ipp"
#endif

#endif // _IMGUIX_WIDGETS_PLOT_COMPACT_METRICS_HPP_INCLUDED
