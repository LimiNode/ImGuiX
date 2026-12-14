#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string_view>
#include <unordered_set>

#include <imgui.h>
#include <imgui_internal.h>
#include <imguix/config/build.hpp>

#ifdef IMGUIX_ENABLE_IMPLOT
#include <implot.h>
#include <imguix/widgets/plot/plot_overlay.hpp>
#endif

namespace ImGuiX::Widgets {

    namespace detail::CompactMetrics {

        using Selection = std::unordered_set<std::string_view>;

        inline void reconcile(const std::vector<MetricBar>& data, CompactMetricsState& state) {
            auto& ids = state.selected_source_ids;
            if (!state.is_source_selection_initialized) {
                ids.clear();
                for (const auto& bar : data) ids.push_back(bar.id);
                state.is_source_selection_initialized = !ids.empty();
            } else {
                Selection available;
                for (const auto& bar : data) available.insert(bar.id);
                ids.erase(std::remove_if(ids.begin(), ids.end(), [&](const auto& id) {
                    return !available.count(id);
                }), ids.end());
            }
            if (std::find(ids.begin(), ids.end(), state.chosen_group_id) == ids.end())
                state.chosen_group_id.clear();
        }

        inline void adjacent(float width) {
            const float edge = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
            if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <= edge)
                ImGui::SameLine();
        }

        inline void toolbar(const std::vector<MetricBar>& data, CompactMetricsState& state,
                            const CompactMetricsConfig& config) {
            bool has_item = false;
            if (!config.title.empty()) {
                ImGui::AlignTextToFramePadding();
                ImGui::TextWrapped("%s", config.title.c_str());
                has_item = true;
            }
            if (config.show_selector) {
                auto caption = (state.is_source_panel_open ? "- " : "+ ") + config.sources;
                if (config.is_available && !data.empty())
                    caption += " (" + std::to_string(state.selected_source_ids.size()) + "/" +
                               std::to_string(data.size()) + ")";
                if (has_item) adjacent(ImGui::CalcTextSize(caption.c_str()).x + 2 * ImGui::GetStyle().FramePadding.x);
                if (ImGui::Button((caption + "###toggle").c_str()))
                    state.is_source_panel_open = !state.is_source_panel_open;
                has_item = true;
            }
#ifdef IMGUIX_ENABLE_IMPLOT
            const auto option = [&](const std::string& label, const char* id, bool& value) {
                if (has_item) adjacent(ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x +
                                       ImGui::CalcTextSize(label.c_str()).x);
                ImGui::Checkbox((label + id).c_str(), &value);
                has_item = true;
            };
            option(config.legend, "###legend", state.show_legend);
            option(config.annotations, "###annotations", state.show_annotations);
#endif
        }

        inline ImVec4 sourceColor(const MetricBar& bar) {
#ifdef IMGUIX_ENABLE_IMPLOT
            const auto key = ImHashData(bar.id.data(), bar.id.size());
            return ImPlot::GetColormapColor(static_cast<int>(key % ImPlot::GetColormapSize()));
#else
            (void)bar;
            return ImGui::GetStyleColorVec4(ImGuiCol_CheckMark);
#endif
        }

        inline void sourceList(const std::vector<MetricBar>& data, CompactMetricsState& state,
                               const CompactMetricsConfig& config, const char* payload_type) {
            const auto& style = ImGui::GetStyle();
            const auto buttonWidth = [&](const std::string& label) {
                return ImGui::CalcTextSize(label.c_str()).x + 2.0f * style.FramePadding.x;
            };
            const float buttons = buttonWidth(config.all) + style.ItemSpacing.x + buttonWidth(config.clear);
            const float desired = std::max(buttons + style.ScrollbarSize,
                config.selector_width > 0 ? config.selector_width : 14.0f * ImGui::GetFontSize());
            const float available = ImGui::GetContentRegionAvail().x;
            // Stack on narrow surfaces instead of compressing the chart or clipping actions.
            const bool beside = available >= desired + style.ItemSpacing.x + 28.0f * ImGui::GetFontSize();
            const float width = beside ? desired : available;
            const int count = static_cast<int>(data.size());
            const int rows = std::min(count, std::max(1, config.max_rows));
            const float button_rows = buttons + style.ScrollbarSize <= width ? 1.0f : 2.0f;
            const float height = button_rows * ImGui::GetFrameHeightWithSpacing() +
                                 rows * ImGui::GetTextLineHeightWithSpacing();
            if (ImGui::BeginChild("metric_sources", ImVec2(width, height))) {
                auto& ids = state.selected_source_ids;
                if (ImGui::Button((config.all + "###all").c_str())) {
                    ids.clear();
                    for (const auto& bar : data) ids.push_back(bar.id);
                }
                adjacent(buttonWidth(config.clear));
                if (ImGui::Button((config.clear + "###clear").c_str())) {
                    ids.clear();
                    state.chosen_group_id.clear();
                }
                // Toggling can reallocate the selection, so own this lookup's keys.
                const std::unordered_set<std::string> selected(ids.begin(), ids.end());
                ImGuiListClipper clipper;
                clipper.Begin(count);
                while (clipper.Step()) {
                    for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
                        const auto& bar = data[static_cast<std::size_t>(i)];
                        const auto& caption = bar.source_label.empty() ? bar.label : bar.source_label;
                        const bool checked = selected.count(bar.id) != 0;
                        ImGui::PushID(static_cast<int>(ImHashData(bar.id.data(), bar.id.size())));
                        const auto origin = ImGui::GetCursorScreenPos();
                        const float line = ImGui::GetTextLineHeight();
                        if (ImGui::Selectable("##series", checked, 0, ImVec2(0, line))) {
                            if (checked) {
                                ids.erase(std::remove(ids.begin(), ids.end(), bar.id), ids.end());
                                if (state.chosen_group_id == bar.id) state.chosen_group_id.clear();
                            } else ids.push_back(bar.id);
                        }
                        // A single item covers marker and label; arbitrary display text never becomes its ID.
                        auto* draw = ImGui::GetWindowDrawList();
                        draw->AddCircleFilled(ImVec2(origin.x + line * 0.5f, origin.y + line * 0.5f),
                                              line * 0.3f, ImGui::GetColorU32(sourceColor(bar)));
                        draw->PushClipRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), true);
                        draw->AddText(ImVec2(origin.x + line + style.ItemInnerSpacing.x, origin.y),
                                      ImGui::GetColorU32(ImGuiCol_Text), caption.c_str());
                        draw->PopClipRect();
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", caption.c_str());
                        if (payload_type && ImGui::BeginDragDropSource()) {
                            ImGui::SetDragDropPayload(payload_type, bar.id.data(), bar.id.size(), ImGuiCond_Once);
                            ImGui::TextUnformatted(caption.c_str());
                            ImGui::EndDragDropSource();
                        }
                        ImGui::PopID();
                    }
                }
            }
            ImGui::EndChild();
            if (beside) ImGui::SameLine();
        }

#ifdef IMGUIX_ENABLE_IMPLOT
        inline bool observed(const MetricBar& bar) {
            return bar.value && std::isfinite(*bar.value);
        }

        inline void bars(const std::vector<const MetricBar*>& visible, CompactMetricsState& state,
                         const CompactMetricsConfig& config) {
            double low = 0.0, high = 0.0;
            float widest = ImGui::GetFontSize();
            ImGuiID signature = ImGui::GetID("##view");
            for (const auto* bar : visible) {
                widest = std::max(widest, ImGui::CalcTextSize(bar->label.c_str()).x);
                const auto key = ImHashData(bar->id.data(), bar->id.size());
                signature = ImHashData(&key, sizeof(key), signature);
                if (!observed(*bar)) continue;
                low = std::min(low, *bar->value);
                high = std::max(high, *bar->value);
            }
            if (config.range && std::isfinite(config.range->first) && std::isfinite(config.range->second) &&
                config.range->first < config.range->second) {
                low = config.range->first;
                high = config.range->second;
            } else if (low == high) {
                low = -1.0;
                high = 1.0;
            } else {
                if (std::isfinite(low * 1.08)) low *= 1.08;
                if (std::isfinite(high * 1.08)) high *= 1.08;
            }
            signature = ImHashData(&low, sizeof(low), signature);
            signature = ImHashData(&high, sizeof(high), signature);
            const auto fit = state.last_view == signature ? ImPlotCond_Once : ImPlotCond_Always;
            state.last_view = signature;
            ImPlot::SetupAxis(ImAxis_X1, nullptr, ImPlotAxisFlags_NoGridLines);
            ImPlot::SetupAxis(ImAxis_Y1, config.unit.empty() ? nullptr : config.unit.c_str());
            ImPlot::SetupAxisLimits(ImAxis_X1, -0.65, static_cast<double>(visible.size()) - 0.35, fit);
            ImPlot::SetupAxisLimits(ImAxis_Y1, low, high, fit);
            // Keep selection authoritative; native legend buttons must not hide an exported source.
            ImPlot::SetupLegend(ImPlotLocation_NorthEast, ImPlotLegendFlags_NoButtons);
            const float room = std::max(1.0f, ImGui::GetContentRegionAvail().x - ImGui::GetFontSize() * 5);
            const auto capacity = std::max(1, static_cast<int>(room / (widest + ImGui::GetFontSize())));
            const auto stride = (visible.size() - 1) / capacity + 1;
            std::vector<double> ticks;
            std::vector<const char*> names;
            for (std::size_t i = 0; i < visible.size(); i += stride) {
                ticks.push_back(static_cast<double>(i));
                names.push_back(visible[i]->label.c_str());
            }
            ImPlot::SetupAxisTicks(ImAxis_X1, ticks.data(), static_cast<int>(ticks.size()), names.data());
            for (std::size_t i = 0; i < visible.size(); ++i) {
                const MetricBar& bar = *visible[i];
                if (!observed(bar)) continue;
                const double x = static_cast<double>(i);
                const auto color = sourceColor(bar);
                const auto item = bar.label + "###bar" + std::to_string(ImHashData(bar.id.data(), bar.id.size()));
                ImPlot::SetNextFillStyle(color);
                if (state.chosen_group_id == bar.id)
                    ImPlot::SetNextLineStyle(ImGui::GetStyleColorVec4(ImGuiCol_Text), 2.0f);
                ImPlot::PlotBars(item.c_str(), &x, &*bar.value, 1, 0.65);
                const bool hovered = ImPlot::IsPlotHovered() && std::abs(ImPlot::GetPlotMousePos().x - x) <= 0.4;
                if (!hovered && !state.show_annotations) continue;
                char fallback[64]{};
                std::snprintf(fallback, sizeof(fallback), "%.6g", *bar.value);
                const auto value = bar.value_label.empty()
                    ? std::string(fallback) + (config.unit.empty() ? "" : " " + config.unit) : bar.value_label;
                if (state.show_annotations)
                    ImPlot::Annotation(x, *bar.value, color, ImVec2(0, *bar.value < 0 ? 5.0f : -5.0f),
                                       true, "%s", value.c_str());
                if (hovered) {
                    ImGui::SetTooltip("%s: %s%s%s", bar.label.c_str(), value.c_str(),
                                      bar.detail.empty() ? "" : "\n", bar.detail.c_str());
                    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) state.chosen_group_id = bar.id;
                }
            }
        }

        inline void plot(const std::vector<MetricBar>& data, CompactMetricsState& state,
                         const CompactMetricsConfig& config, const char* payload_type) {
            const std::unordered_set<std::string> selection(state.selected_source_ids.begin(),
                                                             state.selected_source_ids.end());
            std::vector<const MetricBar*> visible;
            if (config.is_available) {
                for (const auto& bar : data)
                    if (!config.show_selector || selection.count(bar.id)) visible.push_back(&bar);
            }
            const bool has_values = std::any_of(visible.begin(), visible.end(),
                                                 [](const auto* bar) { return observed(*bar); });
            const float height = config.plot_height > 0 ? config.plot_height : ImGui::GetFontSize() * 15.0f;
            const auto flags = ImPlotFlags_NoTitle | ImPlotFlags_NoMenus | ImPlotFlags_NoMouseText |
                               (has_values && state.show_legend ? 0 : ImPlotFlags_NoLegend);
            // A transient empty canvas must not overwrite live axes, zoom or legend items.
            if (!ImPlot::BeginPlot(has_values ? "##values" : "##empty", ImVec2(-1, height), flags)) return;
            if (has_values) {
                bars(visible, state, config);
            } else {
                ImPlot::SetupAxes(nullptr, nullptr, ImPlotAxisFlags_NoDecorations, ImPlotAxisFlags_NoDecorations);
                PlotEmptyMessage(config.is_available && !data.empty() && visible.empty()
                                 ? config.no_selection.c_str() : config.empty_message.c_str());
            }
            if (config.show_selector && config.is_available && ImPlot::BeginDragDropTargetPlot()) {
                if (const auto* payload = ImGui::AcceptDragDropPayload(payload_type)) {
                    if (payload->Data && payload->DataSize > 0) {
                        const std::string id(static_cast<const char*>(payload->Data), payload->DataSize);
                        const auto exists = [&](const MetricBar& bar) { return bar.id == id; };
                        if (!selection.count(id) && std::any_of(data.begin(), data.end(), exists))
                            state.selected_source_ids.push_back(id);
                    }
                }
                ImPlot::EndDragDropTarget();
            }
            ImPlot::EndPlot();
        }
#endif

    } // namespace detail::CompactMetrics

    IMGUIX_IMPL_INLINE void MetricsPlot(const std::vector<MetricBar>& data, CompactMetricsState& state,
                                        const CompactMetricsConfig& config) {
        namespace Compact = detail::CompactMetrics;
        ImGui::PushID(config.id);
        if (config.show_selector && config.is_available) Compact::reconcile(data, state);
        Compact::toolbar(data, state, config);
#ifdef IMGUIX_ENABLE_IMPLOT
        char payload[32]{};
        std::snprintf(payload, sizeof(payload), "IMGUIX_METRIC_%08X", ImGui::GetID("##drag"));
#else
        const char* payload = nullptr;
#endif
        if (config.show_selector && config.is_available && !data.empty() && state.is_source_panel_open)
            Compact::sourceList(data, state, config, payload);
#ifdef IMGUIX_ENABLE_IMPLOT
        Compact::plot(data, state, config, payload);
#else
        ImGui::TextWrapped("%s", config.disabled_message.c_str());
#endif
        ImGui::PopID();
    }

} // namespace ImGuiX::Widgets
