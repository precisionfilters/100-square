//! square_test: desktop tester for the 100-square boards over Modbus RTU.

#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod gui;

use eframe::egui;

fn main() -> eframe::Result {
    let options = eframe::NativeOptions {
        viewport: egui::ViewportBuilder::default()
            .with_title("square_test - 100-square Modbus tester")
            .with_inner_size([1280.0, 860.0])
            .with_min_inner_size([800.0, 500.0]),
        ..Default::default()
    };
    eframe::run_native(
        "square_test",
        options,
        Box::new(|cc| Ok(Box::new(gui::app::App::new(cc)))),
    )
}
