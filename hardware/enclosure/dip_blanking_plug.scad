// ============================================================================
// RetroModem-ESP — Snap-In Rear DIP Switch Blanking Plug
// ============================================================================
// Optional snap-in blanking cover for the rear 8-position DIP switch cutout
// (22.40 x 7.20 mm) when the optional PCF8574 I2C DIP switch bank is omitted.
// ============================================================================

include <params.scad>

module dip_blanking_plug() {
    plug_w = rear_dip_cutout_w - 0.35;
    plug_h = rear_dip_cutout_h - 0.35;
    flange_w = rear_dip_cutout_w + 3.0;
    flange_h = rear_dip_cutout_h + 3.0;

    union() {
        // Outer flush flange
        translate([-flange_w / 2, -flange_h / 2, 0])
            cube([flange_w, flange_h, 1.4]);

        // Friction-fit body plug
        translate([-plug_w / 2, -plug_h / 2, 1.35])
            cube([plug_w, plug_h, case_wall + 0.4]);
    }
}

dip_blanking_plug();
