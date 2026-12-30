//! Theme choice survives a restart, and NO_COLOR strips the palette.

mod support;

use support::FakeControl;
use tui::theme::{self, ThemeName};
use tui::THEME_STORE_FILE;

#[test]
fn cycle_theme_writes_the_label_and_the_next_start_reads_it() {
    let dir = tempfile::tempdir().unwrap();
    let fake = FakeControl::with_empty_hub();
    let mut app = support::new_app(&fake, dir.path().to_path_buf());
    assert_eq!(app.theme_name, ThemeName::Grok);

    app.cycle_theme();
    assert_eq!(app.theme_name, ThemeName::Dracula);
    let stored = std::fs::read_to_string(dir.path().join(THEME_STORE_FILE)).unwrap();
    assert_eq!(stored.trim(), "Dracula");

    let restarted = support::new_app(&fake, dir.path().to_path_buf());
    assert_eq!(restarted.theme_name, ThemeName::Dracula);
}

#[test]
fn no_color_resolve_keeps_the_name_and_resets_colours() {
    let theme = tui::Theme::resolve(ThemeName::Solarized, true);
    assert_eq!(theme.name, ThemeName::Solarized);
    assert_eq!(theme.accent, ratatui::style::Color::Reset);
    assert_eq!(theme.fg, ratatui::style::Color::Reset);
    assert!(theme::no_color_value(Some(std::ffi::OsStr::new("1"))));

    // Pill/danger styles under NO_COLOR must not emit hardcoded Black/White.
    let pill = theme.pill_style(theme.accent);
    assert_eq!(pill.fg, None);
    assert_eq!(pill.bg, None);
    assert!(pill.add_modifier.contains(ratatui::style::Modifier::REVERSED));

    let danger = theme.danger_confirm_style(theme.error);
    assert_eq!(danger.fg, None);
    assert_eq!(danger.bg, None);
    assert!(danger.add_modifier.contains(ratatui::style::Modifier::REVERSED));
}

#[test]
fn theme_command_dark_alias_persists() {
    let dir = tempfile::tempdir().unwrap();
    let fake = FakeControl::with_empty_hub();
    let mut app = support::new_app(&fake, dir.path().to_path_buf());
    app.command_input = String::from("theme dark");
    app.execute_command();
    assert_eq!(app.theme_name, ThemeName::Dark);
    let restarted = support::new_app(&fake, dir.path().to_path_buf());
    assert_eq!(restarted.theme_name, ThemeName::Dark);
}
