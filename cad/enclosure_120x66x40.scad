// ============================================================================
// CUSTOM ESP32-S3 RF / IR / GPS HANDHELD ENCLOSURE (120 x 66 x 40 mm)
// ============================================================================

$fn = 48;

// --- VIEW / EXPORT MODE ---
// "both"   = Bottom tray & top lid side by side for inspection
// "bottom" = Bottom tray only (ready for STL export)
// "top"    = Top lid only (flipped or upright, ready for STL export)
part_mode   = "both";
flip_top    = false;   // Set true when exporting "top" to print face-down
show_ghosts = false;    // Semi-transparent component clearance check
side_gap    = 14.0;    // Gap between the two halves in "both" mode

// --- SHELL DIMENSIONS ---
shell_l    = 120.0;
shell_w    = 66.0;
shell_h    = 40.0;     // Entire enclosure height = 40.0 mm
wall       = 2.0;
corner_r   = 4.0;
bottom_fil = 3.5;      // Ergonomic bottom-edge palm fillet radius at Z = 0
split_z    = 24.0;     // Seam Z (24mm bottom tray + 16mm top lid)

// --- MALE / FEMALE SEAM SPECS ---
tongue_w   = 0.8;      // Male tongue thickness
tongue_h   = 1.8;      // Male tongue height above split_z
groove_w   = 1.2;      // Female groove width
groove_d   = 2.0;      // Female groove depth into lid rim

// --- TOLERANCE BUFFERS ---
buf        = 0.5;      // Standard +0.5 mm fit buffer
bat_buf    = 1.0;      // +1.0 mm buffer for LiPo pouch

// --- NOSE IR & SMA ANTENNA HOLES (X = 0 Front Nose Wall) ---
ir_tx_pcb    = [19.5 + buf, 15.5 + buf, 1.6];
ir_tx_hole_d = 5.4;
ir_tx_y      = 22.0;

ir_rx_pcb    = [18.7 + buf, 14.5 + buf, 1.6]; // Mounted upside-down
ir_rx_hole_d = 6.2;
ir_rx_y      = 44.0;

sma_hole_d   = 9.3 + buf; // 9.8 mm
sma_y_left   = 9.5;
sma_y_right  = shell_w - 9.5; // 56.5 mm
nose_z       = 10.5;

// --- CEILING RAILS (Slide-in channels with bottom retention lips) ---
rail_drop  = 3.2;      // Shallow ceiling rail height
rail_wall  = 1.5;

// 1.3" OLED Rail: 33.3 x 35.3 mm (+0.5 mm buffer -> 33.8 x 35.8 mm)
// OLED Window:    22.8 x 35.1 mm (horizontal across Y)
oled_rail_x = 33.3 + buf;                   // 33.8 mm along X
oled_rail_y = 35.3 + buf;                   // 35.8 mm across Y
oled_win_x  = 22.8;                         // 22.8 mm along X
oled_win_y  = 35.1;                         // 35.1 mm across Y
oled_x      = 12.0;                         // X: 12.0..45.8 mm

// NEO-6M GPS tucked in middle ceiling bridge
gps_rail_x = 26.6 + buf;                    // 27.1 mm along X
gps_rail_y = 36.0 + buf;                    // 36.5 mm across Y
gps_x      = 48.0;                          // X: 48.0..75.1 mm

// Joystick moved LOWER toward thumb zone (X = 92.0 mm center)
joy_pcb    = [27.2 + buf, 38.5 + buf, 1.6]; // 27.7 x 39.0 mm
joy_cone_d = 27.0;
joy_x      = 92.0;                          // Rails X: 78.15..105.85 mm

// --- SIDE RADIO RAILS (+0.5 mm buffered) ---
nrf_pcb    = [41.1 + buf, 15.9 + buf, 1.6]; // 41.6 x 16.4 mm (Left wall)
cc_pcb     = [27.8 + buf, 15.9 + buf, 1.6]; // 28.3 x 16.4 mm (Right wall)

// --- FLOOR COMPONENTS ---
bat_dim    = [65.0 + bat_buf, 24.5 + bat_buf, 10.0]; // 66.0 x 25.5 x 10.0 mm
bat_pos    = [shell_l - wall - bat_dim[0] - 1.5, 3.6, wall];

sd_dim     = [42.0 + buf, 24.0 + buf, 1.6]; // 42.5 x 24.5 mm
sd_pos     = [7.0, 3.6, wall];

esp_dim    = [63.3, 28.0, 12.5];            // Lengthwise tape zone
esp_pos    = [14.0, 33.5, wall];

// --- BOTTOM END WALL CUTOUTS (X = 120.0 mm) ---
usbc_w     = 9.5;
usbc_h     = 3.7;
usbc_y     = bat_pos[1] + bat_dim[1]/2;
usbc_z     = wall + 4.8;

sw_w       = 20.5 + buf;                    // 21.0 mm
sw_h       = 14.6 + buf;                    // 15.1 mm
sw_y       = 36.0;
sw_z       = wall + 2.5;

// ============================================================================
// HELPER MODULES
// ============================================================================

module rounded_box(l, w, h, r) {
    hull() {
        for (x = [r, l - r])
            for (y = [r, w - r])
                translate([x, y, 0])
                    cylinder(r = r, h = h);
    }
}

module filleted_bottom_box(l, w, h, r_xy, r_z) {
    rz = min(r_z, r_xy, h - 0.5);
    hull() {
        for (x = [r_xy, l - r_xy])
            for (y = [r_xy, w - r_xy])
                translate([x, y, rz]) {
                    sphere(r = rz);
                    cylinder(r = r_xy, h = h - rz);
                }
    }
}

module wall_ring(l, w, h, r, inset, t) {
    outer_r = max(0.5, r - inset);
    inner_r = max(0.5, r - inset - t);
    difference() {
        translate([inset, inset, 0])
            rounded_box(l - 2*inset, w - 2*inset, h, outer_r);
        translate([inset + t, inset + t, -0.1])
            rounded_box(l - 2*(inset + t), w - 2*(inset + t), h + 0.2, inner_r);
    }
}

module usbc_slot(slot_w, slot_h, depth) {
    r = slot_h / 2;
    rotate([0, 90, 0])
        hull() {
            translate([0, -(slot_w/2 - r), 0]) cylinder(r = r, h = depth);
            translate([0,  (slot_w/2 - r), 0]) cylinder(r = r, h = depth);
        }
}

module floor_pcb_rail(pcb_l, pcb_w, rail_h = 3.2, lip = 0.8) {
    rw = 1.4;
    lip_z = 0.8;
    translate([0, -rw, 0])
        cube([pcb_l, rw, rail_h]);
    translate([0, 0, rail_h - lip_z])
        cube([pcb_l, lip, lip_z]);

    translate([0, pcb_w, 0])
        cube([pcb_l, rw, rail_h]);
    translate([0, pcb_w - lip, rail_h - lip_z])
        cube([pcb_l, lip, lip_z]);

    translate([-rw, -rw, 0])
        cube([rw, pcb_w + 2*rw, rail_h]);
}

module ceiling_pcb_rail(pcb_x, pcb_y, drop = rail_drop, lip_y = 0.5) {
    rw = rail_wall;
    lip_z = 0.9;

    translate([0, -rw, -drop])
        cube([pcb_x, rw, drop]);
    translate([0, 0, -drop])
        cube([pcb_x, lip_y, lip_z]);

    translate([0, pcb_y, -drop])
        cube([pcb_x, rw, drop]);
    translate([0, pcb_y - lip_y, -drop])
        cube([pcb_x, lip_y, lip_z]);

    translate([-rw, -rw, -drop])
        cube([rw, pcb_y + 2*rw, drop]);
}

module side_radio_rail(pcb_l, pcb_h, rail_d = 3.0) {
    rw = 1.4;
    translate([0, 0, 0])
        cube([pcb_l, rail_d, rw]);
    translate([0, 0, pcb_h + rw])
        cube([pcb_l, rail_d, rw]);
    translate([pcb_l, 0, 0])
        cube([rw, rail_d, pcb_h + 2*rw]);
}

// ============================================================================
// BOTTOM TRAY (Z = 0 to split_z, rounded bottom palm edge + male tongue)
// ============================================================================
module bottom_tray() {
    tongue_inset = (wall - tongue_w) / 2;
    inner_fil = max(0.8, bottom_fil - wall);

    difference() {
        union() {
            difference() {
                filleted_bottom_box(shell_l, shell_w, split_z, corner_r, bottom_fil);
                translate([wall, wall, wall])
                    filleted_bottom_box(shell_l - 2*wall, shell_w - 2*wall, split_z, corner_r - wall, inner_fil);
            }

            translate([0, 0, split_z - 0.05])
                wall_ring(shell_l, shell_w, tongue_h + 0.05, corner_r, tongue_inset, tongue_w);
        }

        translate([-0.5, sma_y_left, nose_z])
            rotate([0, 90, 0])
                cylinder(d = sma_hole_d, h = wall + 1.0);

        translate([-0.5, ir_tx_y, nose_z])
            rotate([0, 90, 0])
                cylinder(d = ir_tx_hole_d, h = wall + 1.0);

        translate([-0.5, ir_rx_y, nose_z])
            rotate([0, 90, 0])
                cylinder(d = ir_rx_hole_d, h = wall + 1.0);

        translate([-0.5, sma_y_right, nose_z])
            rotate([0, 90, 0])
                cylinder(d = sma_hole_d, h = wall + 1.0);

        translate([shell_l - wall - 0.5, usbc_y, usbc_z])
            usbc_slot(usbc_w, usbc_h, wall + 1.0);

        translate([shell_l - wall - 0.5, sw_y, sw_z])
            cube([wall + 1.0, sw_w, sw_h]);
    }

    translate([wall + 1.2, ir_tx_y - ir_tx_pcb[1]/2, wall])
        floor_pcb_rail(ir_tx_pcb[0], ir_tx_pcb[1], 4.0, 0.6);

    translate([wall + 1.2, ir_rx_y - ir_rx_pcb[1]/2, wall])
        floor_pcb_rail(ir_rx_pcb[0], ir_rx_pcb[1], 4.0, 0.6);

    translate(sd_pos)
        floor_pcb_rail(sd_dim[0], sd_dim[1], 3.4, 0.7);

    translate([bat_pos[0] - 1.4, bat_pos[1] - 1.4, wall])
        cube([bat_dim[0] + 1.4, 1.4, 2.5]);
    translate([bat_pos[0] - 1.4, bat_pos[1] + bat_dim[1], wall])
        cube([bat_dim[0] + 1.4, 1.4, 2.5]);
    translate([bat_pos[0] - 1.4, bat_pos[1] - 1.4, wall])
        cube([1.4, bat_dim[1] + 2.8, 2.5]);

    translate([24.0, wall, wall + 2.0])
        side_radio_rail(nrf_pcb[0], nrf_pcb[1], 2.8);

    translate([24.0, shell_w - wall - 2.8, wall + 2.0])
        side_radio_rail(cc_pcb[0], cc_pcb[1], 2.8);
}

// ============================================================================
// TOP LID / FACEPLATE (Z = split_z to shell_h, with female groove underneath)
// ============================================================================
module top_lid() {
    lid_h = shell_h - split_z; // 16.0 mm
    groove_inset = (wall - groove_w) / 2;

    difference() {
        difference() {
            rounded_box(shell_l, shell_w, lid_h, corner_r);
            translate([wall, wall, -0.1])
                rounded_box(shell_l - 2*wall, shell_w - 2*wall, lid_h - wall + 0.1, corner_r - wall);
        }

        translate([0, 0, -0.1])
            wall_ring(shell_l, shell_w, groove_d + 0.1, corner_r, groove_inset, groove_w);

        translate([oled_x + (oled_rail_x - oled_win_x)/2, (shell_w - oled_win_y)/2, lid_h - wall - 0.5])
            cube([oled_win_x, oled_win_y, wall + 1.0]);

        translate([joy_x, shell_w/2, lid_h - wall - 0.5])
            cylinder(d = joy_cone_d, h = wall + 1.0);
    }

    ceil_z = lid_h - wall;

    translate([oled_x, (shell_w - oled_rail_y)/2, ceil_z])
        ceiling_pcb_rail(oled_rail_x, oled_rail_y, rail_drop, 0.35);

    translate([gps_x, (shell_w - gps_rail_y)/2, ceil_z])
        ceiling_pcb_rail(gps_rail_x, gps_rail_y, rail_drop, 0.8);

    translate([joy_x - joy_pcb[0]/2, (shell_w - joy_pcb[1])/2, ceil_z])
        ceiling_pcb_rail(joy_pcb[0], joy_pcb[1], rail_drop, 0.8);
}

// ============================================================================
// GHOST CLEARANCE VISUALIZER (Non-printing reference)
// ============================================================================
module ghost_components() {
    %translate(bat_pos)
        cube(bat_dim);

    %translate(sd_pos)
        cube([sd_dim[0], sd_dim[1], 4.5]);

    %translate(esp_pos)
        cube(esp_dim);

    %translate([0, sma_y_left, nose_z])
        rotate([0, 90, 0])
            cylinder(d = sma_hole_d, h = 14.0);
    %translate([0, sma_y_right, nose_z])
        rotate([0, 90, 0])
            cylinder(d = sma_hole_d, h = 14.0);
}

// ============================================================================
// RENDER ASSEMBLY
// ============================================================================
if (part_mode == "bottom") {
    bottom_tray();
    if (show_ghosts) ghost_components();
} else if (part_mode == "top") {
    if (flip_top) {
        translate([0, shell_w, shell_h - split_z])
            rotate([180, 0, 0])
                top_lid();
    } else {
        top_lid();
    }
} else {
    bottom_tray();
    translate([0, shell_w + side_gap, 0])
        top_lid();
    if (show_ghosts) ghost_components();
}