// ============================================================================
// RetroModem-ESP — Canonical Mechanical Datum & Parametric Dimensions
// ============================================================================
// All dimensions are in millimeters (mm).
// Coordinate System Convention (Enclosure Global Frame):
//   - X axis: Left (-X) to Right (+X), centered at X = 0
//   - Y axis: Front (-Y) to Rear (+Y), centered at Y = 0
//   - Z axis: Bottom (Z = 0 at underside of base) to Top (+Z)
//
// Ground-Truth Reference Sources:
//   1. Espressif ESP32-S3-DevKitC-1 v1.1 Mechanical DXF
//      (DXF_ESP32-S3-DevKitC-1_V1.1_20220429.dxf):
//      - Board outline: 25.40 mm x 62.74 mm (62.865 mm max with antenna tab)
//      - Dual 22-pin 2.54 mm headers: X pitch = 22.86 mm (0.900"),
//        Y span = 53.34 mm (21 * 2.54 mm, Y = 7.96 mm to 61.30 mm from USB edge)
//      - Dual USB ports at Y = 0 edge: centerlines at X = 6.00 mm (UART)
//        and X = 19.40 mm (Native USB OTG), spacing = 13.40 mm.
//   2. Adafruit MAX98357A I2S Class-D Mono Amp Breakout (Adafruit #3006 .brd):
//      - Board outline: 17.78 mm (0.70") x 19.05 mm (0.75")
//      - 2x M2.5 mounting holes (2.5 mm drill): spacing = 12.70 mm (0.50"),
//        located 2.54 mm (0.10") from the top edge.
//      - 7-pin 2.54 mm header along bottom edge; 2-pin 3.5 mm terminal block at top.
//   3. Standard Panel-Mount D-Sub DE-9 (DB9) Female/Male Connector (e.g. Amphenol):
//      - Overall shell flange: 30.81 mm x 12.55 mm
//      - #4-40UNC jackscrew / M3 mounting hole center-to-center: 24.99 mm (25.00 mm)
//      - Rear-entry D-shroud cutout: 20.50 mm wide x 11.40 mm high
//   4. Standard 4-Pin 0.96" SSD1306 I2C 128x64 OLED Module:
//      - PCB outline: 27.30 mm x 27.80 mm
//      - 4x M2 mounting holes (2.0 mm drill): 23.00 mm (X) x 23.50 mm (Y)
//      - Active glass viewport window: 24.50 mm (X) x 14.50 mm (Y)
//   5. Standard 3mm (T-1) Diffused Through-Hole LEDs (DIN 41868):
//      - Lens body diameter: 3.00 mm +/- 0.10 mm
//      - Base flange rim diameter: 3.80 mm .. 4.00 mm, flange thickness: 1.00 mm
//      - Lead pitch: 2.54 mm (allows direct 2-pin DuPont female housing connection)
//   6. Standard KCD11 Snap-In Mini Rocker Switch:
//      - Panel cutout: 13.60 mm x 9.20 mm (for 15 mm x 10.5 mm bezel frame)
// ============================================================================

// --- Global Rendering Resolution ---
$fn = 48;

// --- 1. Canonical #12 / #11 4x M3 Carrier Mounting Pattern ---
// Shared between the #11 DevKit Carrier Sled and standard 100x80 mm board datum.
datum_board_w          = 100.00;  // X width of canonical internal carrier footprint
datum_board_d          = 80.00;   // Y depth of canonical internal carrier footprint
datum_mount_pitch_x    = 92.00;   // X distance between M3 corner mounting holes (4.0 mm inset)
datum_mount_pitch_y    = 72.00;   // Y distance between M3 corner mounting holes (4.0 mm inset)
datum_m3_through_d     = 3.40;    // M3 clearance through-hole diameter
datum_m3_pilot_d       = 2.65;    // M3 self-tapping pilot bore diameter
datum_m3_head_d        = 6.20;    // M3 socket/pan head counterbore clearance

// --- 2. Outer Desktop Modem Enclosure Envelope ---
// Low-profile 1980s/1990s USRobotics Courier / Hayes Smartmodem desktop form factor.
case_outer_w           = 128.00;  // Overall width (X)
case_outer_d           = 108.00;  // Overall depth (Y)
case_top_h             = 32.00;   // Top shell height (Z)
case_wall              = 2.60;    // Primary perimeter shell wall thickness
case_roof_t            = 2.60;    // Top shell roof thickness
case_corner_r          = 3.50;    // Vertical corner fillet radius

// --- 3. Front Bezel Geometry (9x 3mm Status LEDs + 0.96" I2C OLED) ---
// The front bezel slides/snaps into the front opening of the top shell and
// is retained by 2x M3 lateral boss tabs (0.30 mm clearance per side).
bezel_plate_w          = case_outer_w - 2 * case_wall - 1.20; // 121.60 mm
bezel_plate_h          = case_top_h - case_roof_t - 0.80;     // 28.60 mm
bezel_plate_t          = 2.80;    // Front faceplate thickness

// 9x Front-Panel Status LEDs: PWR, WIFI, AA, OH, SD, RD, TR, CS, CD
led_count              = 9;
led_pitch_x            = 8.50;    // 8.50 mm center-to-center spacing (total span = 68.0 mm)
led_row_center_x       = -16.00;  // Shifted left to balance OLED window on the right
led_row_z              = 12.50;   // Z height of LED centerline above base datum
led_lens_bore_d        = 3.15;    // Front light-pipe bore for 3.0 mm T-1 LED lens dome
led_collar_id          = 3.25;    // Friction-fit retention collar ID for T-1 LED body/flange
led_collar_od          = 6.40;    // Outer diameter of rear retention collar + light baffle
led_collar_depth       = 6.50;    // Depth of rear light-baffle tube (accepts 2-pin DuPont housing)
led_slot_w             = 1.50;    // Expansion relief slot width in friction-fit collar

// 0.96" I2C OLED Display Window & M2 Mounting Bosses (Right side of Front Bezel)
oled_center_x          = 38.00;   // X center of OLED viewport on front panel
oled_center_z          = 14.50;   // Z center of OLED viewport
oled_window_w          = 24.50;   // Active glass cutout width
oled_window_h          = 14.00;   // Active glass cutout height (clears M2 bosses at +/-11.75 mm)
oled_pcb_w             = 27.60;   // Rear alignment pocket width for 27.3 mm OLED PCB
oled_pcb_h             = 28.10;   // Rear alignment pocket height for 27.8 mm OLED PCB
oled_mount_pitch_x     = 23.00;   // M2 mounting hole X spacing
oled_mount_pitch_y     = 23.50;   // M2 mounting hole Z spacing
oled_m2_pilot_d        = 1.75;    // M2 self-tapping pilot bore diameter
oled_m2_boss_od        = 4.20;    // M2 boss outer diameter (inner edge at +/-9.65 mm Z, clears +/-7.00 mm window)
oled_m2_boss_h         = 4.00;    // Stand-off height so glass sits flush behind bezel window

// --- 4. Rear Panel Cutouts (DB9 RS-232 + USB-C + Rocker Switch + Optional DIP) ---
// Located on the rear wall (+Y = +case_outer_d/2) of the top shell.
rear_db9_center_x      = -28.00;  // Left-rear: DB9 DCE RS-232 port
rear_db9_center_z      = 12.00;
rear_db9_cutout_w      = 20.60;   // D-sub 9 shroud rectangular clearance width
rear_db9_cutout_h      = 11.40;   // D-sub 9 shroud clearance height
rear_db9_screw_pitch   = 25.00;   // Standard 24.99 mm (#4-40 / M3) jackscrew hole spacing
rear_db9_screw_d       = 3.30;    // Clears #4-40 (2.84 mm) and M3 (3.0 mm) jackscrews

rear_usbc_center_x     = 8.00;    // Center-rear: USB-C / DevKit USB cable port opening
rear_usbc_center_z     = 10.50;
rear_usbc_cutout_w     = 14.00;   // Wide enough for USB-C overmold or panel-mount extension
rear_usbc_cutout_h     = 8.00;

rear_rocker_center_x   = 38.00;   // Right-rear: KCD11 snap-in power rocker switch
rear_rocker_center_z   = 12.50;
rear_rocker_cutout_w   = 13.60;   // Standard KCD11 13.6 x 9.2 mm panel cutout
rear_rocker_cutout_h   = 9.20;

rear_dip_center_x      = 8.00;    // Upper-center rear (directly above USB-C): Optional 8-pos DIP bank
rear_dip_center_z      = 23.00;
rear_dip_cutout_w      = 22.40;   // Standard 8-pos 2.54 mm DIP switch body window
rear_dip_cutout_h      = 7.20;

// --- 5. Top Shell Acoustic Speaker Chamber & Cooling Louvers ---
speaker_center_x       = -26.00;  // Internal speaker position under top shell roof
speaker_center_y       = -6.00;
speaker_od             = 40.00;   // Standard 40 mm 4/8-ohm 2W-3W miniature mylar/paper speaker
speaker_baffle_id      = 36.40;   // Acoustic aperture diameter
speaker_baffle_od      = 44.40;   // Retention ring outer diameter
speaker_baffle_h       = 5.00;    // Downward acoustic seal ring height

// --- 6. DevKit + Breakout Carrier Sled (hardware/enclosure/devkit_carrier_sled.scad) ---
// Drops onto the canonical 92.0 x 72.0 mm M3 mounting pattern and provides
// dedicated cradles for the ESP32-S3-DevKitC-1, MAX98357A I2S amp breakout,
// RS-232 transceiver breakout, and jumper harness tie-downs.
sled_plate_w           = datum_board_w;  // 100.00 mm
sled_plate_d           = datum_board_d;  // 80.00 mm
sled_plate_t           = 2.60;           // Base carrier plate thickness

// ESP32-S3-DevKitC-1 v1.1 dimensions (verified from Espressif DXF):
devkit_pcb_w           = 25.40;   // Exact width from DXF: 25.40 mm
devkit_pcb_d           = 62.87;   // Exact length from DXF: 62.74 mm .. 62.865 mm
devkit_clearance       = 0.45;    // Print tolerance around PCB edges
devkit_pin_row_pitch_x = 22.86;   // Exact 0.900" (22.86 mm) between 22-pin header rows
devkit_pin_row_span_y  = 53.34;   // 21 * 2.54 mm = 53.34 mm pin row length
devkit_pin_trough_w    = 3.40;    // Width of clearance trough for downward soldered header pins
devkit_pin_trough_h    = 3.50;    // Depth of pin clearance trough in raised cradle rails
devkit_cradle_center_x = 8.00;    // Aligned with rear USB-C cutout at X = +8.00 mm
devkit_cradle_center_y = 2.00;    // Rear USB edge at Y = +33.44 mm; rear end-stop stays <= Y = +35.64 mm
devkit_rail_h          = 5.20;    // Elevates PCB so downward 2.54 mm header pins clear the sled floor

// Adafruit MAX98357A I2S Class-D Amp Breakout (verified from Adafruit #3006 .brd):
max98357_pcb_w         = 17.78;   // 0.700"
max98357_pcb_d         = 19.05;   // 0.750"
max98357_hole_pitch_x  = 12.70;   // 0.500" (15.24 - 2.54 mm)
max98357_hole_offset_y = 6.985;   // 16.51 - 9.525 = +6.985 mm from board center
max98357_m25_pilot_d   = 2.15;    // M2 / M2.5 self-tapping pilot bore
max98357_center_x      = -29.00;  // Left-front quadrant of carrier sled (clear of corner M3 standoff)
max98357_center_y      = -18.00;
max98357_boss_h        = 4.00;

// RS-232 Full-Modem Breakout Cradle (MAX3243 / 2x MAX3232 / Pololu 23201a or 30x40 mini-perf):
rs232_cradle_w         = 32.00;   // Universal pocket width with M2.5/M3 clamping bosses
rs232_cradle_d         = 34.00;   // Universal pocket depth
rs232_center_x         = -24.00;  // Left-rear quadrant (behind rear DB9 cutout, clear of M3 pillar)
rs232_center_y         = 14.00;
