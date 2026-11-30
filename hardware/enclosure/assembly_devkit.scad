// ============================================================================
// RetroModem-ESP — Full DevKit + Jumper Build Enclosure Assembly Preview
// ============================================================================
// Combines `top_shell.scad`, `front_bezel.scad`, and `devkit_carrier_sled.scad`
// in their assembled global coordinates for fitment verification and exploded
// previewing.
//
// Pass `-D explode=25` to render an exploded assembly view.
// ============================================================================

include <params.scad>
use <front_bezel.scad>
use <devkit_carrier_sled.scad>
use <top_shell.scad>
use <dip_blanking_plug.scad>

explode = 0; // Set > 0 (e.g. 25) for exploded view

module devkit_enclosure_assembly() {
    // 1. Top Shell (retro beige)
    color([0.88, 0.85, 0.76])
        translate([0, 0, explode])
            top_shell();

    // 2. Front Bezel (charcoal dark grey, seated at front -Y bay of top shell)
    color([0.22, 0.22, 0.24])
        translate([0, -case_outer_d / 2 - explode, 0])
            front_bezel();

    // 3. DevKit + Breakout Carrier Sled (seated against internal M3 standoffs at Z = 5.0 - sled_plate_t)
    color([0.20, 0.45, 0.32])
        translate([0, 0, 5.0 - sled_plate_t - explode * 0.8])
            devkit_carrier_sled();
}

devkit_enclosure_assembly();
