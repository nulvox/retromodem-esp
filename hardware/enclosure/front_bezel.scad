// ============================================================================
// RetroModem-ESP — Front Bezel (9x 3mm Status LEDs + 0.96" I2C OLED Window)
// ============================================================================
// Shared between the DevKit/Jumper build and future PCB builds.
// Features:
//   - 9 discrete 3mm (T-1) LED light-pipe bores (PWR, WIFI, AA, OH, SD, RD,
//     TR, CS, CD) at 8.50 mm pitch.
//   - Recessed front legend labels above each LED.
//   - Rear split friction-fit retention collars + light-baffle tubes so loose
//     3mm THT LEDs on 2-pin DuPont female jumper housings snap securely into
//     the bezel with zero light bleed between adjacent indicators.
//   - Recessed viewport window, PCB alignment pocket, and 4x M2 mounting bosses
//     for a standard 0.96" (SSD1306) 128x64 I2C OLED module.
//   - 2x lateral M3 mounting ears to bolt inside the top shell front opening.
//
// Print Orientation:
//   - Face-down on the build plate (front surface at Z = 0 in print frame,
//     rear collars and M2 OLED bosses pointing upward +Z) — requires zero
//     supports.
// ============================================================================

include <params.scad>

// Compute X center of LED index i (0..8)
function led_x_pos(i) =
    led_row_center_x + (i - (led_count - 1) / 2) * led_pitch_x;

// Front-panel LED legend strings (matches modem_pins.h left-to-right order)
led_labels = ["PWR", "WIFI", "AA", "OH", "SD", "RD", "TR", "CS", "CD"];

module front_bezel() {
    difference() {
        union() {
            // 1. Primary front faceplate (centered on X, Z = 0..bezel_plate_h, Y = 0..bezel_plate_t)
            translate([-bezel_plate_w / 2, 0, 0])
                cube([bezel_plate_w, bezel_plate_t, bezel_plate_h]);

            // 2. Rear 3mm LED friction-fit retention collars & light-baffle tubes
            for (i = [0 : led_count - 1]) {
                translate([led_x_pos(i), bezel_plate_t - 0.05, led_row_z])
                    rotate([-90, 0, 0])
                        cylinder(d = led_collar_od, h = led_collar_depth + 0.05);
            }

            // 3. Continuous horizontal stiffening & light-baffle rib tying LED collars together
            translate([led_x_pos(0), bezel_plate_t - 0.05, led_row_z - 1.1])
                cube([led_x_pos(led_count - 1) - led_x_pos(0), 3.0, 2.2]);

            // 4. OLED rear PCB alignment frame & 4x M2 stand-off bosses
            for (dx = [-oled_mount_pitch_x / 2, oled_mount_pitch_x / 2]) {
                for (dz = [-oled_mount_pitch_y / 2, oled_mount_pitch_y / 2]) {
                    translate([oled_center_x + dx, bezel_plate_t - 0.05, oled_center_z + dz])
                        rotate([-90, 0, 0])
                            cylinder(d = oled_m2_boss_od, h = oled_m2_boss_h + 0.05);
                }
            }

            // 5. Lateral M3 retention tabs (mate with top shell side bosses at Z = 14.5 mm)
            translate([-bezel_plate_w / 2, bezel_plate_t - 0.05, 9.5])
                cube([9.0, 7.0, 10.0]);
            translate([bezel_plate_w / 2 - 9.0, bezel_plate_t - 0.05, 9.5])
                cube([9.0, 7.0, 10.0]);
        }

        // --- Subtractive Cutouts ---

        // A. 9x 3mm LED front lens through-bores + rear friction-fit counterbores + expansion slots
        for (i = [0 : led_count - 1]) {
            // Through-bore for 3.0 mm T-1 LED dome
            translate([led_x_pos(i), -0.5, led_row_z])
                rotate([-90, 0, 0])
                    cylinder(d = led_lens_bore_d, h = bezel_plate_t + 1.0);

            // Rear friction-fit collar bore for T-1 LED body & 2-pin DuPont housing
            translate([led_x_pos(i), 1.40, led_row_z])
                rotate([-90, 0, 0])
                    cylinder(d = led_collar_id, h = bezel_plate_t + led_collar_depth + 1.0);

            // Rear entry chamfer for easy LED insertion
            translate([led_x_pos(i), bezel_plate_t + led_collar_depth - 1.2, led_row_z])
                rotate([-90, 0, 0])
                    cylinder(d1 = led_collar_id, d2 = led_collar_id + 1.4, h = 1.3);

            // Vertical compliance slit across rear collar so 3.8 mm LED base flange snaps in snugly
            translate([led_x_pos(i) - led_slot_w / 2, bezel_plate_t + 1.0, led_row_z - led_collar_od / 2 - 0.5])
                cube([led_slot_w, led_collar_depth + 1.0, led_collar_od + 1.0]);

            // Recessed front legend engraving above each LED (carved 0.65 mm deep into front face Y = 0)
            translate([led_x_pos(i), 0.65, led_row_z + 4.8])
                rotate([90, 0, 0])
                    linear_extrude(height = 0.80)
                        text(led_labels[i], size = 2.2, halign = "center", valign = "center",
                             font = "Liberation Sans:style=Bold");
        }

        // B. Classic horizontal vintage modem bezel accent groove above LED legends
        translate([-bezel_plate_w / 2 + 6.0, -0.15, bezel_plate_h - 4.5])
            cube([bezel_plate_w - 52.0, 0.80, 1.4]);

        // C. 0.96" I2C OLED active viewport window + front bevel + rear glass recess + M2 pilot holes
        // Active glass through-window
        translate([oled_center_x - oled_window_w / 2, -0.5, oled_center_z - oled_window_h / 2])
            cube([oled_window_w, bezel_plate_t + 1.0, oled_window_h]);

        // Rear recess pocket for OLED glass ribbon & active panel (sits 1.2 mm into rear of bezel plate,
        // confined between Z = oled_center_z +/- 9.2 mm so the 4x M2 bosses at +/-11.75 mm remain uncut)
        translate([oled_center_x - oled_pcb_w / 2, bezel_plate_t - 1.20, oled_center_z - 9.20])
            cube([oled_pcb_w, 1.40, 18.40]);

        // 4x M2 self-tapping pilot holes in OLED mounting bosses
        for (dx = [-oled_mount_pitch_x / 2, oled_mount_pitch_x / 2]) {
            for (dz = [-oled_mount_pitch_y / 2, oled_mount_pitch_y / 2]) {
                translate([oled_center_x + dx, bezel_plate_t - 0.8, oled_center_z + dz])
                    rotate([-90, 0, 0])
                        cylinder(d = oled_m2_pilot_d, h = oled_m2_boss_h + 2.0);
            }
        }

        // D. Lateral M3 mounting holes through side retention tabs (X-axis)
        for (side = [-1, 1]) {
            translate([side * (bezel_plate_w / 2 - 4.5), bezel_plate_t + 3.5, 14.5])
                rotate([0, 90, 0])
                    cylinder(d = datum_m3_pilot_d, h = 10.0, center = true);
        }
    }
}

front_bezel();
