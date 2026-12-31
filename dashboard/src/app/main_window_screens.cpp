#include "app/main_window.hpp"

#include "screens/extract/extract_screen.hpp"
#include "app/account_badge.hpp"
#include "app/launcher_server_control.hpp"
#include "core/ca_control.hpp"
#include "core/layout_keys.hpp"
#include "core/reminder_status.hpp"
#include "core/theme.hpp"
#include "core/nav_registry.hpp"
#include "core/url_policy.hpp"
#include "ui/frame/layout_store.hpp"
#include "screens/agents/register.hpp"
#include "screens/ca_chat/register.hpp"
#include "screens/ca_journal/register.hpp"
#include "screens/ca_memory/register.hpp"
#include "screens/ca_graph/register.hpp"
#include "screens/ca_topology/register.hpp"
#include "screens/ca_ops/register.hpp"
#include "screens/ca_overview/ca_overview_screen.hpp"
#include "screens/ca_overview/register.hpp"
#include "screens/bus/bus_model.hpp"
#include "core/json/json_lite.hpp"
#include "screens/ca_tasks/register.hpp"
#include "screens/ca_board/register.hpp"
#include "screens/ca_schedule/register.hpp"
#include "screens/ca_channels/register.hpp"
#include "screens/ca_terminals/register.hpp"
#include "screens/ca_settings/ca_settings_screen.hpp"
#include "screens/ca_settings/register.hpp"
#include "screens/ca_orchestrate/register.hpp"
#include "screens/whiteboard/register.hpp"
#include "screens/atlas/shell/register.hpp"
#include "screens/blind/blind_screen.hpp"
#include "screens/bus/bus_screen.hpp"
#include "screens/cast/register.hpp"
#include "screens/figure_lab/screen/register.hpp"
#include "screens/crawl/crawl_screen.hpp"
#include "screens/deduplicator/screen.hpp"
#include "screens/curate/register.hpp"
#include "screens/dataset/register.hpp"
#include "screens/ballots/register.hpp"
#include "screens/today/register.hpp"
#include "screens/caption_review/register.hpp"
#include "screens/drafts/drafts_screen.hpp"
#include "screens/economy/economy_screen.hpp"
#include "screens/bot_arena/register.hpp"
#include "screens/practice_drills/register.hpp"
#include "screens/playtests/playtests_screen.hpp"
#include "screens/editor/editor_screen.hpp"
#include "screens/gallery/register.hpp"
#include "screens/inspect/register.hpp"
#include "screens/jobs/register.hpp"
#include "screens/hpo/register.hpp"
#include "screens/hints/register.hpp"
#include "screens/library/register.hpp"
#include "screens/lore_editor/register.hpp"
#include "screens/paintover/register.hpp"
#include "screens/daily_sketch/register.hpp"
#include "screens/media/register.hpp"
#include "screens/overview/register.hpp"
#include "screens/presets/presets_screen.hpp"
#include "screens/private_catalog/private_catalog_screen.hpp"
#include "screens/provenance/provenance_screen.hpp"
#include "screens/provenance_join/register.hpp"
#include "screens/research/register.hpp"
#include "screens/workbench/register.hpp"
#include "screens/telemetry/register.hpp"
#include "screens/server/register.hpp"
#include "screens/bench_review/register.hpp"
#include "screens/report/report_screen.hpp"
#include "screens/report_card/register.hpp"
#include "screens/review/review_screen.hpp"
#include "screens/search/search_screen.hpp"
#include "screens/stats/stats_screen.hpp"
#include "screens/stage_cursor/register.hpp"
#include "screens/time_log/register.hpp"
#include "screens/stitch/stitch_screen.hpp"
#include "screens/stitch/workspace_screen.hpp"
#include "screens/stitch_lineage/register.hpp"
#include "screens/stitch_repair/register.hpp"
#include "screens/studio/register.hpp"
#include "screens/tasks/register.hpp"
#include "screens/tasks/tasks_screen.hpp"
#include "screens/training/training_screen.hpp"

namespace rp::dashboard {

void MainWindow::register_default_screens() {
  defer_nav_rebuild_ = true;

  auto reg = [&](ScreenDescriptor d, std::function<std::unique_ptr<Screen>()> fn) {
    register_screen_factory(std::move(d), std::move(fn));
  };

  // Keep canonical default descriptor ordering while lazily creating widgets on first use.
  std::map<std::string, ScreenDescriptor> defaults;
  for (const auto& d : default_screen_descriptors()) {
    defaults[d.id] = d;
  }
  auto desc_or = [&](const std::string& id, const char* label, const char* group,
                     const char* summary) -> ScreenDescriptor {
    if (auto it = defaults.find(id); it != defaults.end()) return it->second;
    return ScreenDescriptor{id, label, group, summary};
  };

  // The Agents group (Agent-Assistants, plan §5): talks to the control server's /ca/ routes.
  reg(desc_or(ca::kHomeScreenId, "Agents Home", "Agents",
              "CA control health and the live Agents screens"),
      [this]() { return agents::create_ca_home_screen(stack_); });
  reg(desc_or("ca-chat", "Chat", "Agents", "Team channels: read, search, reply and post as human"),
      [this]() { return agents::create_ca_chat_screen(stack_); });
  reg(desc_or("ca-memory", "Memory", "Agents",
              "Agent memory: search, detail, links and the memory graph"),
      [this]() { return agents::create_ca_memory_screen(stack_); });
  reg(desc_or("ca-graph", "Graph", "Agents",
              "Knowledge graph: notes, typed links, hyperedges and semantic neighbours"),
      [this]() { return agents::create_ca_graph_screen(stack_); });
  reg(desc_or("ca-journal", "Journal", "Agents", "Audit events for review and agents' private journals"),
      [this]() { return agents::create_ca_journal_screen(stack_); });
  reg(desc_or("ca-topology", "Orion Topology", "Agents",
              "3D graph of agents, messages, goals and Hub wakes"),
      [this]() { return ca_topology::create_ca_topology_screen(stack_); });
  reg(desc_or("ca-overview", "Agent Overview", "Agents",
              "Work dashboard: usage KPIs, waiting questions, live Hub charts, task timeline and activity"),
      [this]() {
        auto scr = ca_overview_ops::create_ca_overview_screen(stack_);
        if (auto* ov = dynamic_cast<ca_overview_ops::CaOverviewScreen*>(scr.get())) {
          ov->set_waiting_questions_count(questions_waiting_count_,
                                          oldest_waiting_question_age_minutes_);
          if (auto* w = qobject_cast<ca_overview_ops::CaOverviewWidget*>(ov->widget())) {
            QObject::connect(w, &ca_overview_ops::CaOverviewWidget::open_questions_requested,
                             this, [this]() { open_next_waiting_question(); });
            QObject::connect(
                w, &ca_overview_ops::CaOverviewWidget::timeline_drawer_requested, this,
                [this](const QString& focus_id, const QString& title, const QString& summary,
                       const QString& provenance_tag) {
                  open_timeline_drawer(focus_id, title, summary, provenance_tag);
                });
          }
        }
        return scr;
      });
  reg(desc_or("ca-ops", "Operations", "Agents",
              "System, usage, tools, wakes and the team scorecard"),
      [this]() { return ca_overview_ops::create_ca_ops_screen(stack_); });
  reg(desc_or("ca-tasks", "Workflow Tasks", "Agents",
              "Workflow tasks: stages, timeline, advance, retry and cancel"),
      [this]() { return ca_tasks::create_ca_tasks_screen(stack_); });
  reg(desc_or("ca-board", "Board", "Agents",
              "Kanban board (GitHub and Hub-only cards) and git branches"),
      [this]() { return ca_board::create_ca_board_screen(stack_); });
  reg(desc_or("ca-schedule", "Schedule", "Agents",
              "Scheduled goals, the manual tick and the systemd trigger"),
      [this]() { return ca_schedule::create_ca_schedule_screen(stack_); });
  reg(desc_or("ca-channels", "Channels", "Agents", "Hub chat channels: posts, new channels, delete"),
      [this]() { return ca_channels::create_ca_channels_screen(stack_); });
  reg(desc_or("ca-terminals", "Terminals", "Agents",
              "Terminal grid: harness CLIs in PTYs, saved layouts, llama.cpp and the browser pane"),
      [this]() { return ca_terminals::create_ca_terminals_screen(stack_); });
  reg(desc_or("ca-settings", "Settings", "Agents",
              "Coding-agent settings: workspaces, harnesses, credentials, orchestration and the danger zone"),
      [this]() {
        auto screen = ca_settings::create_ca_settings_screen(stack_);
        wire_account_settings(screen.get());
        return screen;
      });
  reg(desc_or("ca-orchestrate", "Orchestrate", "Agents",
              "Agent team and task runs, harnesses, llama.cpp, remote listeners and approvals"),
      [this]() { return ca_orchestrate::create_ca_orchestrate_screen(stack_); });
  reg(desc_or("whiteboard", "Whiteboard", "Agents",
              "Spatial note cards and typed relations on a knowledge-store canvas"),
      [this]() { return whiteboard::create_whiteboard_screen(stack_); });

  // Rogue Play's art, atlas, research and pipeline screens.
  reg(desc_or("overview", "Overview", "Command & Telemetry",
              "Pipeline health, review queue counters, and quick jumps"),
      [this]() { return overview::create_overview_screen(stack_); });
  reg(desc_or("atlas", "Atlas", "Command & Telemetry",
              "Interactive lore world map, §7 relationship graph, and cited canon inspector"),
      [this]() { return atlas_shell::create_atlas_screen(stack_); });
  reg(desc_or("hints", "Hints", "Command & Telemetry",
              "Cross writes the fix; agents may hint or review without a patch"),
      [this]() { return hints::create_hints_screen(stack_); });
  reg(desc_or("lore_editor", "Lore Editor", "Command & Telemetry",
              "Hand-written atlas entries and manual links; agents only flag contradictions"),
      [this]() { return lore_editor::create_lore_editor_screen(stack_); });
  reg(desc_or("daily_sketch", "Daily Sketch", "Command & Telemetry",
              "Timed daily prompt; Cross saves his own drawing; gallery shows only saved sketches"),
      [this]() { return daily_sketch::create_daily_sketch_screen(stack_); });
  reg(desc_or("cast", "Cast", "Command & Telemetry", "Character statistics"),
      [this]() { return cast::create_cast_screen(stack_); });
  reg(desc_or("figure_lab", "Figure Lab", "Command & Telemetry",
              "Measure concept art and character models against the cards; preview proportions"),
      [this]() { return figure_lab::create_figure_lab_screen(stack_); });
  reg(desc_or("stats", "Stats", "Command & Telemetry", "Dataset and pipeline statistics"),
      []() { return std::make_unique<stats::StatsScreen>(); });
  reg(desc_or("economy", "Economy", "Command & Telemetry", "Cost ledger and spend breakdown"),
      []() { return std::make_unique<economy::EconomyScreen>(); });
  reg(desc_or("bot_arena", "Bot Arena", "Command & Telemetry",
              "Load Cross's player file, run a match against rp_sim bots, show the result"),
      []() { return bot_arena::create_bot_arena_screen(); });
  reg(desc_or("practice-drills", "Practice Drills", "Command & Telemetry",
              "Lean proofs, optimization models and routing checked against solvers"),
      []() { return practice_drills::create_practice_drills_screen(); });
  reg(desc_or("time-log", "Time Log", "Command & Telemetry",
              "Daily minutes worked by hand versus delegated; Cross enters the numbers"),
      [this]() { return time_log::create_time_log_screen(stack_); });
  reg(desc_or("playtests", "Playtests", "Command & Telemetry",
              "Playtest sessions: notes, scores, media, telemetry, and build comparison"),
      []() { return std::make_unique<playtests::PlaytestsScreen>(); });
  reg(desc_or("bus", "Agent Bus & Questions", "Command & Telemetry",
              "Questions waiting on Cross (answer in place), task board, claims & GPU slots, and raw feed"),
      [this]() {
        auto scr = std::make_unique<bus::BusScreen>();
        auto* bus_raw = scr.get();
        QObject::connect(bus_raw, &bus::BusScreen::questions_waiting_changed, this,
                         [this, bus_raw](int count, const QString& newest_id,
                                         const QString& newest_title, const QString& newest_from) {
                           set_questions_waiting_count(count, newest_id, newest_title, newest_from,
                                                       bus_raw->oldest_waiting_age_minutes());
                         });
        return scr;
      });
  reg(desc_or("telemetry", "Command Telemetry", "Command & Telemetry",
              "Dense live view: GPU slots, job queue, HPO studies, bench trends, agent bus (read-only)"),
      []() { return telemetry::create_telemetry_screen(); });
  reg(desc_or("server", "Server", "Command & Telemetry",
              "Start, stop and attach the control server: health, PID, uptime, live log"),
      [this]() { return server::create_server_screen(stack_, server_control_); });
  reg(desc_or("report", "Report", "Command & Telemetry", "Exportable pipeline reports"),
      []() { return std::make_unique<report::ReportScreen>(); });

  reg(desc_or("ballots", "Ballot Hub", "Art Review",
              "Card bake-offs (#468-#470), identity pilot (#477), same-character trial (#521), tag proposals (#516)"),
      [this]() { return ballots::create_ballot_hub_screen(stack_); });
  reg(desc_or("today", "Today", "Today",
              "Habits, inbox, due tasks and recall cards for the current Lisbon day"),
      [this]() { return today::create_today_screen(stack_); });
  reg(desc_or("blind", "Blind", "Art Review", "Blind A/B preference comparison"),
      []() { return std::make_unique<blind::BlindScreen>(); });
  reg(desc_or("editor", "Editor", "Art Review", "Quick image crop, rotate, and adjustments"),
      []() { return std::make_unique<editor::EditorScreen>(); });
  reg(desc_or("review", "Review", "Art Review",
              "Visual review of stills, clips, and 3D assets"),
      []() { return std::make_unique<review::ReviewScreen>(); });
  reg(desc_or("gallery", "Gallery", "Art Review", "Browse generated gallery images"),
      [this]() { return gallery::create_gallery_screen(stack_); });
  reg(desc_or("media", "Media", "Art Review", "Browse concepts, clips, models, and outfits"),
      [this]() { return media::create_media_screen(stack_); });
  reg(desc_or("inspect", "Inspect", "Art Review", "Side-by-side image diff and metrics"),
      [this]() { return inspect::create_inspect_screen(stack_); });
  reg(desc_or("paintover", "Paintover", "Art Review",
              "Layered canvas over a still; Cross paints, agents only measure"),
      [this]() { return paintover::create_paintover_screen(stack_); });
  reg(desc_or("tasks", "Tasks", "Art Review",
              "Overseer task queue: pending, in progress, done, rejected, and ask-block answers"),
      [this]() { return tasks::create_tasks_screen(stack_); });
  reg(desc_or("jobs", "Job Queue", "Art Review",
              "Art jobs, PNG edits, overseer rating, Keep/Reject decisions, and ComfyUI probe"),
      [this]() { return jobs::create_jobs_screen(stack_); });

  reg(desc_or("studio", "Art & 3D Studio", "Creation & Pipeline", "Measure art and compare the cast"),
      [this]() { return studio::create_studio_screen(stack_); });
  reg(desc_or("curate", "Curate", "Creation & Pipeline", "Art sets and catalog curation"),
      [this]() { return curate::create_curate_screen(stack_); });
  reg(desc_or("drafts", "Drafts", "Creation & Pipeline", "Prompt drafts and assistant"),
      [this]() { return std::make_unique<drafts::DraftsScreen>(stack_); });
  reg(desc_or("presets", "Presets", "Creation & Pipeline", "Local model cards and dashboard rules"),
      [this]() { return std::make_unique<presets::PresetsScreen>(stack_); });
  reg(desc_or("training", "Training", "Creation & Pipeline",
              "Training plan, network variants, and dataset browser"),
      [this]() { return std::make_unique<training::TrainingScreen>(stack_); });
  reg(desc_or("report_card", "Report Card", "Creation & Pipeline",
              "Advisory training report card and blind checkpoint tournament"),
      []() { return report_card::create_report_card_screen(); });
  reg(desc_or("provenance", "Provenance", "Creation & Pipeline", "Provenance log table"),
      [this]() { return std::make_unique<provenance::ProvenanceScreen>(stack_); });
  reg(desc_or("provenance_join", "Provenance join", "Creation & Pipeline",
              "Join provenance by evidence strength and preview a rerun"),
      [this]() { return provenance_join::create_provenance_join_screen(stack_); });
  reg(desc_or("research", "Research", "Creation & Pipeline",
              "Research journals, experiment runs with side-by-side images, and launching new runs"),
      [this]() { return research::create_research_screen(stack_); });
  reg(desc_or("hpo", "HPO Studies", "Creation & Pipeline",
              "Read-only HPO studies: Pareto front, parameter importance, trials, and trial images"),
      [this]() { return hpo::create_hpo_screen(stack_); });
  reg(desc_or("bench-review", "Bench Review", "Creation & Pipeline",
              "Read-only style-lab run browser: score trends, per-shot dino_cos deltas, sheets"),
      [this]() { return bench_review::create_bench_review_screen(stack_); });
  reg(desc_or("workbench", "Graph Builder", "Creation & Pipeline",
              "ML-model & solver node editor validated against L0 rp-component@1 with L2 config export"),
      [this]() { return workbench::create_workbench_screen(stack_); });
  reg(desc_or("stage-cursor", "Stage Cursor", "Creation & Pipeline",
              "Step a finished run: overlay only after alignment, cached and unsampled marks, one cursor"),
      [this]() { return stage_cursor::create_stage_cursor_screen(stack_); });

  reg(desc_or("crawl", "Crawl", "Dataset & Models", "Dataset source crawl runner"),
      []() { return std::make_unique<crawl::CrawlScreen>(); });
  reg(desc_or("extract", "Extract", "Dataset & Models",
              "Direct libmpv video frame extractor, scrubber, range/cuts, and gallery"),
      [this]() { return std::make_unique<ExtractScreen>(stack_); });
  reg(desc_or("stitch", "Stitch", "Dataset & Models",
              "Merge frames into layouts, GIFs, or ASP/OpenCV panoramas"),
      []() { return std::make_unique<stitch::StitchScreen>(); });
  reg(desc_or("stitch-workspace", "Stitch Workspace", "Dataset & Models",
              "Inspect ASP match graph and adjust panorama frame transforms"),
      []() { return std::make_unique<stitch::StitchWorkspaceScreen>(); });
  reg(desc_or("stitch_lineage", "Stitch Lineage", "Dataset & Models",
              "Read-only stitch edit history and output lineage"),
      [this]() { return stitch_lineage::create_stitch_lineage_screen(stack_); });
  reg(desc_or("stitch-repair", "Stitch Repair", "Dataset & Models",
              "Hand-placed seams and masks with stitch compare views"),
      [this]() { return stitch_repair::create_stitch_repair_screen(stack_); });
  reg(desc_or("library", "Library", "Dataset & Models",
              "Workflows, prompt recipes, style block, pinned custom nodes, and model ledger"),
      [this]() { return library::create_library_screen(stack_); });
  reg(desc_or("search", "Search", "Dataset & Models", "Tag query builder and catalog search"),
      [this]() { return std::make_unique<search::SearchScreen>(stack_); });
  reg(desc_or("private_catalog", "References", "Dataset & Models",
              "Reference library: crawled and collected source art with tiers, sources and curator notes"),
      [this]() {
        auto screen = std::make_unique<private_catalog::PrivateCatalogScreen>(stack_);
        wire_catalog_screen(screen.get());
        return screen;
      });
  reg(desc_or("deduplicator", "Deduplicator", "Dataset & Models", "Review duplicate images"),
      [this]() { return std::make_unique<deduplicator::DeduplicatorScreen>(stack_); });
  reg(desc_or("dataset", "Dataset", "Dataset & Models", "Catalog statistics and pass-rate health"),
      [this]() { return dataset::create_dataset_screen(stack_); });
  reg(desc_or("caption_review", "Caption Review", "Dataset & Models",
              "Inspect training images, edit captions and review adapter briefs"),
      [this]() { return caption_review::create_caption_review_screen(stack_); });

  defer_nav_rebuild_ = false;
  rebuild_nav_tree(nav_filter_ ? nav_filter_->text() : QString());
}

ScreenContext MainWindow::make_context() const {
  auto* self = const_cast<MainWindow*>(this);
  ScreenContext ctx;
  ctx.api = api_;
  ctx.settings = settings_;
  ctx.data_root = screen_data_root_.empty() ? data_root_ : screen_data_root_;
  ctx.ca_data_root = data_root_;
  ctx.repo_root = repo_root_;
  ctx.navigate = [self](const NavigationRequest& req) { self->navigate_to(req); };
  ctx.set_status = [self](const std::string& msg) {
    self->footer_status_->setText(QString::fromStdString(msg));
  };
  return ctx;
}

void MainWindow::register_screen_factory(ScreenDescriptor descriptor,
                                         std::function<std::unique_ptr<Screen>()> factory) {
  if (descriptor.id.empty() || !factory) return;
  const std::string id = descriptor.id;
  const bool is_new = !screens_.count(id) && !screen_factories_.count(id);
  if (is_new) {
    screen_order_.push_back(id);
  }
  screen_factories_[id] = LazyFactory{std::move(descriptor), std::move(factory)};
  if (!defer_nav_rebuild_) {
    rebuild_nav_tree(nav_filter_ ? nav_filter_->text() : QString());
  }
}

void MainWindow::register_screen(std::unique_ptr<Screen> screen) {
  if (!screen) return;
  const ScreenDescriptor desc = screen->descriptor();
  if (desc.id.empty()) return;

  const bool is_new = !screens_.count(desc.id) && !screen_factories_.count(desc.id);
  const auto existing = screens_.find(desc.id);
  if (existing != screens_.end()) {
    if (QWidget* old_w = existing->second->widget()) {
      stack_->removeWidget(old_w);
    }
  } else if (is_new) {
    screen_order_.push_back(desc.id);
  }
  screen_factories_.erase(desc.id);

  ScreenContext ctx = make_context();
  ctx.allow_session_restore = should_restore_screen_on_open(desc.id);
  screen->attach(ctx);
  if (QWidget* w = screen->widget()) {
    stack_->addWidget(w);
    if (desc.id == "tasks") {
      if (auto* tw = qobject_cast<tasks::TasksWidget*>(w)) {
        QObject::connect(tw, &tasks::TasksWidget::tasks_loaded, this,
                         [this](int, int, int unread) {
                           set_tasks_unread_count(unread);
                           refresh_tasks_unread();  // keep the task tray in step
                         });
      }
    }
  }
  if (ctx.allow_session_restore) {
    apply_saved_screen_session(desc.id, screen.get());
  }
  materialized_this_run_.insert(desc.id);
  screens_[desc.id] = std::move(screen);
  if (!defer_nav_rebuild_) {
    rebuild_nav_tree(nav_filter_ ? nav_filter_->text() : QString());
  }

  if (active_screen_id_ == desc.id) {
    navigate_to(NavigationRequest{desc.id, {}});
  }
}

Screen* MainWindow::ensure_screen_materialized(const std::string& resolved_id) const {
  if (auto it = screens_.find(resolved_id); it != screens_.end()) {
    return it->second.get();
  }
  auto fit = screen_factories_.find(resolved_id);
  if (fit == screen_factories_.end()) return nullptr;
  if (materializing_screens_.count(resolved_id) > 0) return nullptr;

  materializing_screens_.insert(resolved_id);
  std::unique_ptr<Screen> created = fit->second.create();
  if (!created) {
    materializing_screens_.erase(resolved_id);
    screen_factories_.erase(resolved_id);
    return nullptr;
  }

  ScreenContext ctx = make_context();
  ctx.allow_session_restore = should_restore_screen_on_open(resolved_id);
  created->attach(ctx);
  if (QWidget* w = created->widget()) {
    stack_->addWidget(w);
    if (resolved_id == "tasks") {
      if (auto* tw = qobject_cast<tasks::TasksWidget*>(w)) {
        auto* self = const_cast<MainWindow*>(this);
        QObject::connect(tw, &tasks::TasksWidget::tasks_loaded, self,
                         [self](int, int, int unread) {
                           self->set_tasks_unread_count(unread);
                           self->refresh_tasks_unread();  // keep the task tray in step
                         });
      }
    }
  }
  if (ctx.allow_session_restore) {
    apply_saved_screen_session(resolved_id, created.get());
  }
  materializing_screens_.erase(resolved_id);
  screen_factories_.erase(resolved_id);
  materialized_this_run_.insert(resolved_id);
  Screen* ptr = created.get();
  screens_[resolved_id] = std::move(created);
  return ptr;
}

ScreenDescriptor MainWindow::descriptor_for_id(const std::string& id) const {
  if (auto it = screens_.find(id); it != screens_.end()) {
    return it->second->descriptor();
  }
  if (auto fit = screen_factories_.find(id); fit != screen_factories_.end()) {
    return fit->second.descriptor;
  }
  return {};
}


}  // namespace rp::dashboard
