// ============================================================================
// RetroModem-ESP — No-PCB DevKit + Breakout Carrier Sled
// ============================================================================
// Drops directly onto the canonical 4x M3 mounting pattern (92.0 x 72.0 mm
// on a 100.0 x 80.0 mm footprint) and provides dedicated screw/snap cradles
// and jumper routing channels for the Strategy A (DevKit + Breakouts + Jumpers)
// build:
//   1. ESP32-S3-DevKitC-1 v1.1 cradle (right/center, aligned with rear USB-C
//      port at X = +8.00 mm). Exact 25.40 mm x 62.87 mm board pocket with
//      dual 22-pin 2.54 mm header clearance troughs at 22.86 mm (0.900") pitch
//      so soldered downward header pins sit completely clear with bottom and
//      side access for female DuPont jumper housings.
//   2. Adafruit MAX98357A I2S Class-D Mono Amp breakout cradle (front-left,
//      X = -30.00 mm, Y = -18.00 mm) with 2x M2/M2.5 mounting bosses at
//      exact 12.70 mm (0.500") spacing matching Adafruit #3006.
//   3. RS-232 Full-Modem Transceiver Breakout cradle (rear-left, X = -28.00 mm,
//      Y = +16.00 mm, directly behind the rear DB9 cutout) with universal
//      M2.5/M3 mounting slots and retention rails for MAX3243 / 2x MAX3232
//      breakouts or a 30x40 mm mini-perfboard.
//   4. Zip-tie arches & wire-routing channels for the 9-LED front bezel
//      DuPont harness and I2C OLED cable.
// ============================================================================

include <params.scad>

module rounded_plate(w, d, h, r) {
    hull() {
        for (dx = [-w / 2 + r, w / 2 - r]) {
            for (dy = [-d / 2 + r, d / 2 - r]) {
                translate([dx, dy, 0])
                    cylinder(r = r, h = h);
            }
        }
    }
}

module devkit_carrier_sled() {
    difference() {
        union() {
            // 1. Base 100.0 x 80.0 mm carrier plate with 3.0 mm corner radii
            rounded_plate(sled_plate_w, sled_plate_d, sled_plate_t, 3.0);

            // 2. 4x M3 Corner Mounting Pads (flush with sled_plate_t = 2.60 mm top surface)
            for (dx = [-datum_mount_pitch_x / 2, datum_mount_pitch_x / 2]) {
                for (dy = [-datum_mount_pitch_y / 2, datum_mount_pitch_y / 2]) {
                    translate([dx, dy, 0])
                        cylinder(d = 8.0, h = sled_plate_t);
                }
            }

            // 3. ESP32-S3-DevKitC-1 v1.1 Elevated Cradle Rails & Retention Clips
            // Elevates PCB by devkit_rail_h (5.20 mm) above sled base so downward
            // 2.54 mm header pins (and female DuPont sockets slipped from below/side)
            // have full clearance.
            translate([devkit_cradle_center_x, devkit_cradle_center_y, sled_plate_t - 0.05]) {
                // Center spine support under ESP32-S3 PCB (between the 22.86 mm pin rows)
                translate([-5.5, -devkit_pcb_d / 2, 0])
                    cube([11.0, devkit_pcb_d, devkit_rail_h + 0.05]);

                // Outer lateral guide walls cradling the 25.40 mm PCB edges
                for (side = [-1, 1]) {
                    translate([side * (devkit_pcb_w / 2 + devkit_clearance + 1.2) - 1.2,
                               -devkit_pcb_d / 2, 0])
                        cube([2.4, devkit_pcb_d, devkit_rail_h + 2.2]);
                }

                // Front & rear PCB end-stops (with wide gap at rear for dual USB ports)
                // Front end-stop (antenna end, Y = -devkit_pcb_d/2, supported on base plate)
                translate([-(devkit_pcb_w / 2 + devkit_clearance + 2.4),
                           -devkit_pcb_d / 2 - 2.2,
                           -(sled_plate_t - 0.05)])
                    cube([devkit_pcb_w + 2 * (devkit_clearance + 2.4),
                          2.2,
                          sled_plate_t + devkit_rail_h + 2.2 - 0.05]);

                // Rear corner end-stops (leaving central 18 mm open for USB-C connectors)
                for (side = [-1, 1]) {
                    translate([side * (devkit_pcb_w / 2 - 1.0) - 3.5,
                               devkit_pcb_d / 2 - 0.2,
                               0])
                        cube([7.0, 2.4, devkit_rail_h + 2.2]);
                }
            }

            // 4. MAX98357A I2S Class-D Amplifier Breakout Cradle (17.78 x 19.05 mm)
            translate([max98357_center_x, max98357_center_y, sled_plate_t - 0.05]) {
                // 2x M2.5 mounting bosses at 12.70 mm (0.50") pitch
                for (dx = [-max98357_hole_pitch_x / 2, max98357_hole_pitch_x / 2]) {
                    translate([dx, max98357_hole_offset_y, 0])
                        cylinder(d = 5.2, h = max98357_boss_h + 0.05);
                }
                // Front & side alignment rim around 17.78 x 19.05 mm breakout
                for (side = [-1, 1]) {
                    translate([side * (max98357_pcb_w / 2 + 1.2) - 1.0,
                               -max98357_pcb_d / 2, 0])
                        cube([2.0, max98357_pcb_d, max98357_boss_h + 1.6]);
                }
                // Rear support ledge under 7-pin header edge
                translate([-max98357_pcb_w / 2, -max98357_pcb_d / 2, 0])
                    cube([max98357_pcb_w, 2.4, max98357_boss_h + 0.05]);
            }

            // 5. RS-232 Transceiver Breakout Cradle (MAX3243 / 2x MAX3232)
            translate([rs232_center_x, rs232_center_y, sled_plate_t - 0.05]) {
                // 4x corner support pillars with M2.5 self-tapping pilot bores
                for (dx = [-rs232_cradle_w / 2 + 3.0, rs232_cradle_w / 2 - 3.0]) {
                    for (dy = [-rs232_cradle_d / 2 + 3.0, rs232_cradle_d / 2 - 3.0]) {
                        translate([dx, dy, 0])
                            cylinder(d = 5.6, h = 4.0 + 0.05);
                    }
                }
                // Lateral guide rails
                for (side = [-1, 1]) {
                    translate([side * (rs232_cradle_w / 2 + 1.1) - 1.0,
                               -rs232_cradle_d / 2 + 4.0, 0])
                        cube([2.0, rs232_cradle_d - 8.0, 5.6]);
                }
            }
        }

        // --- Subtractive Cutouts ---

        // A. 4x Canonical M3 Corner Mounting Through-Holes (92.0 x 72.0 mm pattern)
        for (dx = [-datum_mount_pitch_x / 2, datum_mount_pitch_x / 2]) {
            for (dy = [-datum_mount_pitch_y / 2, datum_mount_pitch_y / 2]) {
                translate([dx, dy, -0.5])
                    cylinder(d = datum_m3_through_d, h = sled_plate_t + 3.0);
            }
        }

        // B. ESP32-S3-DevKitC-1 Dual 22-Pin Header Pin Troughs (at X = +/-11.43 mm)
        // Carved into the elevated cradle rails down to Z = 1.60 mm (leaving a solid
        // 1.60 mm base floor so the carrier sled remains a single continuous plate
        // while giving 3.60 mm of vertical clearance for downward header pins).
        for (side = [-1, 1]) {
            translate([devkit_cradle_center_x + side * (devkit_pin_row_pitch_x / 2) - devkit_pin_trough_w / 2,
                       devkit_cradle_center_y - devkit_pin_row_span_y / 2 - 1.5,
                       1.60])
                cube([devkit_pin_trough_w, devkit_pin_row_span_y + 3.0, devkit_rail_h + 3.0]);
        }

        // Cross-access windows in DevKit center spine for zip-tie & bottom jumper routing
        // Positioned at dy = -21.0 and +21.0 mm; center [-14..+14 mm] left solid for embossed label
        for (dy = [-21.0, 21.0]) {
            translate([devkit_cradle_center_x - 8.0, devkit_cradle_center_y + dy - 3.5, sled_plate_t])
                cube([16.0, 7.0, 3.2]);
        }

        // C. MAX98357A 2x M2.5 Self-Tapping Pilot Holes + 7-Pin Header Trough
        for (dx = [-max98357_hole_pitch_x / 2, max98357_hole_pitch_x / 2]) {
            translate([max98357_center_x + dx,
                       max98357_center_y + max98357_hole_offset_y,
                       1.2])
                cylinder(d = max98357_m25_pilot_d, h = sled_plate_t + max98357_boss_h + 1.0);
        }
        // Recessed pocket under MAX98357A 7-pin header row (leaves 1.40 mm solid floor)
        translate([max98357_center_x - 8.2, max98357_center_y - max98357_pcb_d / 2 - 0.5, 1.40])
            cube([16.4, 3.8, sled_plate_t + max98357_boss_h + 1.0]);

        // D. RS-232 Cradle Corner Pilot Bores & Central Ventilation Window
        for (dx = [-rs232_cradle_w / 2 + 3.0, rs232_cradle_w / 2 - 3.0]) {
            for (dy = [-rs232_cradle_d / 2 + 3.0, rs232_cradle_d / 2 - 3.0]) {
                translate([rs232_center_x + dx, rs232_center_y + dy, 0.8])
                    cylinder(d = max98357_m25_pilot_d, h = sled_plate_t + 5.0);
            }
        }
        translate([rs232_center_x - 10.0, rs232_center_y - 12.0, -0.5])
            cube([20.0, 24.0, sled_plate_t + 1.0]);

        // E. Cable Zip-Tie Slots (3.5 x 1.8 mm pairs) along front and side harness corridors
        for (zp = [[-30.0, -34.0], [-14.0, -34.0], [34.0, -34.0], [-8.0, 0.0], [36.0, 0.0]]) {
            for (sx = [-3.0, 3.0]) {
                translate([zp[0] + sx - 1.0, zp[1] - 2.0, -0.5])
                    cube([2.0, 4.0, sled_plate_t + 1.0]);
            }
        }

        // F. Recessed Alignment Label on Top Surface of DevKit Center Spine
        translate([devkit_cradle_center_x, devkit_cradle_center_y, sled_plate_t + devkit_rail_h - 0.50])
            rotate([0, 0, 90])
                linear_extrude(height = 0.70)
                    text("ESP32-S3-DevKitC", size = 2.4, halign = "center", valign = "center",
                         font = "Liberation Sans:style=Bold");
    }
}

devkit_carrier_sled();
