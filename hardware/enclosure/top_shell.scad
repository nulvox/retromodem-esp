// ============================================================================
// RetroModem-ESP — Vintage Desktop Modem Top Shell
// ============================================================================
// Classic 1980s/1990s USRobotics Courier / Hayes Smartmodem desktop form factor.
// Features:
//   - Transverse cooling louver grooves & acoustic grille vents across top deck.
//   - Internal 40 mm downward speaker acoustic baffle ring with 4x M2.5 clamp
//     bosses so dial tones, DTMF, and V.34 handshakes resonate cleanly.
//   - Front bezel bay with internal stop ledge and 2x lateral M3 side bosses
//     to retain `front_bezel.scad`.
//   - Rear panel cutouts for:
//       1. Panel-mount DB9 DCE RS-232 connector (20.6 x 11.4 mm cutout +
//          25.00 mm #4-40/M3 jackscrew holes).
//       2. USB Type-C port opening (aligned with DevKit sled at X = +8.00 mm).
//       3. KCD11 snap-in power rocker switch (13.6 x 9.2 mm cutout).
//       4. Optional 8-position USRobotics DIP switch window (22.4 x 7.2 mm).
//   - 4x internal corner M3 ceiling pillars matching the canonical 92.0 x 72.0 mm
//     carrier sled mounting pattern (`devkit_carrier_sled.scad`).
//
// Print Orientation:
//   - Print upside-down (top roof resting at build-plate Z = 0) for zero-support
//     printing, or upright with build-plate supports only for the front bay.
// ============================================================================

include <params.scad>

module rounded_box(w, d, h, r) {
    hull() {
        for (dx = [-w / 2 + r, w / 2 - r]) {
            for (dy = [-d / 2 + r, d / 2 - r]) {
                translate([dx, dy, 0])
                    cylinder(r = r, h = h);
            }
        }
    }
}

module top_shell() {
    difference() {
        union() {
            // 1. Main Outer Shell (hollowed below)
            difference() {
                rounded_box(case_outer_w, case_outer_d, case_top_h, case_corner_r);

                // Hollow interior cavity (open at bottom Z = 0 up to Z = case_top_h - case_roof_t)
                translate([0, 0, -0.5])
                    rounded_box(case_outer_w - 2 * case_wall,
                                case_outer_d - 2 * case_wall,
                                case_top_h - case_roof_t + 0.5,
                                max(1.0, case_corner_r - case_wall));
            }

            // 2. Internal 40 mm Speaker Acoustic Chamber Baffle Ring (under roof)
            translate([speaker_center_x, speaker_center_y,
                       case_top_h - case_roof_t - speaker_baffle_h]) {
                difference() {
                    union() {
                        cylinder(d = speaker_baffle_od, h = speaker_baffle_h + 0.1);
                        // 4x M2.5 speaker retainer tab bosses around perimeter
                        for (ang = [45, 135, 225, 315]) {
                            rotate([0, 0, ang])
                                translate([speaker_od / 2 + 2.6, 0, 0])
                                    cylinder(d = 5.4, h = speaker_baffle_h + 0.1);
                        }
                    }
                    // Inner speaker cone cavity (40.4 mm seat step + 36.4 mm acoustic bore)
                    translate([0, 0, -0.5])
                        cylinder(d = speaker_od + 0.5, h = 2.6);
                    translate([0, 0, -0.5])
                        cylinder(d = speaker_baffle_id, h = speaker_baffle_h + 1.0);
                    // 4x M2.5 pilot holes in retainer bosses
                    for (ang = [45, 135, 225, 315]) {
                        rotate([0, 0, ang])
                            translate([speaker_od / 2 + 2.6, 0, -0.5])
                                cylinder(d = 2.15, h = speaker_baffle_h + 0.5);
                    }
                }
            }

            // 3. Front Bezel Stop Rib along inside of Top Roof (at Y = -case_outer_d/2 + bezel_plate_t + 0.15)
            // Runs between X = -50.0 and X = +50.0 to clear the front-left/right M3 corner standoffs.
            translate([-50.0,
                       -case_outer_d / 2 + bezel_plate_t + 0.15,
                       case_top_h - case_roof_t - 0.85])
                cube([100.0, 2.2, 0.90]);

            // 4. 4x Canonical M3 Corner Standoff Pillars (92.0 x 72.0 mm pattern)
            // Extend from inner roof down to Z = 5.05 mm (giving 0.05 mm assembly clearance
            // above the DevKit Carrier Sled seated at Z = 5.00 mm).
            // The rear-right pillar (+46.0, +36.0) is closest to the DevKit right guide wall
            // (X = 22.35 mm), leaving 19.85 mm of clearance.
            for (dx = [-datum_mount_pitch_x / 2, datum_mount_pitch_x / 2]) {
                for (dy = [-datum_mount_pitch_y / 2, datum_mount_pitch_y / 2]) {
                    translate([dx, dy, 5.05])
                        cylinder(d = 7.6, h = case_top_h - case_roof_t - 5.05 + 0.1);
                }
            }
        }

        // --- Subtractive Features ---

        // A. Front Bezel Bay Opening (at -Y front face, Z = 0..bezel_plate_h + 0.15)
        // Clears the front wall and corner fillet transition across the full bezel width
        translate([-bezel_plate_w / 2 - 0.15, -case_outer_d / 2 - 1.0, -0.5])
            cube([bezel_plate_w + 0.30, 1.0 + bezel_plate_t + 0.85, bezel_plate_h + 0.65]);

        // B. Lateral M3 countersunk screw holes on Left/Right walls to lock Front Bezel tabs
        for (side = [-1, 1]) {
            translate([side * (case_outer_w / 2), -case_outer_d / 2 + bezel_plate_t + 3.5, 14.5])
                rotate([0, 90, 0])
                    cylinder(d = datum_m3_through_d, h = case_wall * 3, center = true);
        }

        // C. 4x M3 Pilot Bores in the Internal Corner Standoff Pillars (92.0 x 72.0 mm)
        for (dx = [-datum_mount_pitch_x / 2, datum_mount_pitch_x / 2]) {
            for (dy = [-datum_mount_pitch_y / 2, datum_mount_pitch_y / 2]) {
                translate([dx, dy, 4.5])
                    cylinder(d = datum_m3_pilot_d, h = 18.0);
            }
        }

        // D. Top Deck Vintage Cooling Louver Grooves & Acoustic Speaker Grille Slots
        for (iy = [-4 : 4]) {
            // Aesthetic recessed louver channels across the top roof
            translate([-(case_outer_w / 2 - 10.0), iy * 8.0 - 1.0, case_top_h - 0.90])
                cube([case_outer_w - 20.0, 2.0, 1.2]);
        }
        // Through-roof acoustic speaker grille slots directly over the 40 mm speaker baffle
        for (is = [-3 : 3]) {
            translate([speaker_center_x - 13.0,
                       speaker_center_y + is * 4.0 - 0.9,
                       case_top_h - case_roof_t - 0.5])
                cube([26.0, 1.8, case_roof_t + 1.0]);
        }

        // E. Rear Panel Cutout 1: DB9 RS-232 DCE Connector + 25.00 mm #4-40/M3 Jackscrew Holes
        translate([rear_db9_center_x - rear_db9_cutout_w / 2,
                   case_outer_d / 2 - case_wall - 1.0,
                   rear_db9_center_z - rear_db9_cutout_h / 2])
            cube([rear_db9_cutout_w, case_wall + 2.0, rear_db9_cutout_h]);

        for (sx = [-rear_db9_screw_pitch / 2, rear_db9_screw_pitch / 2]) {
            translate([rear_db9_center_x + sx,
                       case_outer_d / 2 - case_wall - 1.0,
                       rear_db9_center_z])
                rotate([-90, 0, 0])
                    cylinder(d = rear_db9_screw_d, h = case_wall + 2.0);
        }

        // F. Rear Panel Cutout 2: USB Type-C Cable Port Opening
        translate([rear_usbc_center_x - rear_usbc_cutout_w / 2,
                   case_outer_d / 2 - case_wall - 1.0,
                   rear_usbc_center_z - rear_usbc_cutout_h / 2])
            cube([rear_usbc_cutout_w, case_wall + 2.0, rear_usbc_cutout_h]);

        // G. Rear Panel Cutout 3: KCD11 Snap-In Power Rocker Switch (13.6 x 9.2 mm)
        translate([rear_rocker_center_x - rear_rocker_cutout_w / 2,
                   case_outer_d / 2 - case_wall - 1.0,
                   rear_rocker_center_z - rear_rocker_cutout_h / 2])
            cube([rear_rocker_cutout_w, case_wall + 2.0, rear_rocker_cutout_h]);

        // H. Rear Panel Cutout 4: Optional 8-Position USRobotics DIP Switch Window
        translate([rear_dip_center_x - rear_dip_cutout_w / 2,
                   case_outer_d / 2 - case_wall - 1.0,
                   rear_dip_center_z - rear_dip_cutout_h / 2])
            cube([rear_dip_cutout_w, case_wall + 2.0, rear_dip_cutout_h]);

        // I. Recessed Rear Panel Port Labels (carved 0.65 mm deep into outer rear face Y = +case_outer_d/2)
        rear_labels = [
            [rear_db9_center_x,    rear_db9_center_z + 8.4,    "RS-232 DCE"],
            [rear_usbc_center_x,   rear_usbc_center_z + 6.0,   "USB-C"],
            [rear_rocker_center_x, rear_rocker_center_z + 7.4, "POWER"],
            [rear_dip_center_x,    rear_dip_center_z + 5.2,    "SW1-8"]
        ];
        for (lbl = rear_labels) {
            translate([lbl[0], case_outer_d / 2 - 0.65, lbl[1]])
                rotate([90, 0, 180])
                    linear_extrude(height = 0.80)
                        text(lbl[2], size = 2.4, halign = "center", valign = "center",
                             font = "Liberation Sans:style=Bold");
        }
    }
}

top_shell();
