/*
 * Interfaz de usuario (LVGL 8.3).
 *
 * Identidad visual tomada de AxTargetDesign.kt:
 *   persianBlue #0047AB · imperialRed #CC1940 · forestGreen #087846
 *   warningGold #F1C24A · coolWhite #F4F5F9 · ink #0D0D0D · muted #526063
 *
 * Toda modificación de objetos LVGL se hace con axt_display_lock().
 */
#include "axt_ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "axt_board.h"
#include "axt_display.h"
#include "axt_events.h"
#include "axt_storage.h"
#include "axt_voice.h"
#include "lvgl.h"

extern const lv_img_dsc_t axt_logo;

#define COL_PERSIAN 0x0047AB
#define COL_RED 0xCC1940
#define COL_GREEN 0x087846
#define COL_GOLD 0xF1C24A
#define COL_WHITE 0xF4F5F9
#define COL_INK 0x0D0D0D
#define COL_MUTED 0x526063
#define COL_CARD 0xFFFFFF
#define COL_LINE 0xE2E5EC

static lv_obj_t *s_scr[6];
static lv_obj_t *s_time;
static lv_obj_t *s_batt;
static lv_obj_t *s_conn;
static lv_obj_t *s_home_bpm;
static lv_obj_t *s_home_spo2;
static lv_obj_t *s_pill;
static lv_obj_t *s_pill_text;
static lv_obj_t *s_home_voice;
static lv_obj_t *s_health_bpm;
static lv_obj_t *s_health_spo2;
static lv_obj_t *s_health_quality;
static lv_obj_t *s_health_note;
static lv_obj_t *s_chart;
static lv_chart_series_t *s_chart_series;
static lv_obj_t *s_fall_switch;
static lv_obj_t *s_fall_count;
static lv_obj_t *s_event_labels[3];
static lv_obj_t *s_alert_count;
static lv_obj_t *s_alert_hint;
static lv_obj_t *s_settings_ssid;
static lv_obj_t *s_settings_ip;
static lv_obj_t *s_settings_fp;
static lv_obj_t *s_settings_tz;
static lv_obj_t *s_voice_switch;
static lv_obj_t *s_bright_slider;
static lv_obj_t *s_volume_slider;
static lv_obj_t *s_threshold_slider;

static axt_ui_callbacks_t s_cb;
static axt_ui_state_t s_state;
static int16_t s_tz_min;
static uint32_t s_countdown;
static bool s_alert_visible;
static lv_timer_t *s_alert_timer;
static lv_style_t s_style_card;
static lv_style_t s_style_btn;
static bool s_styles_ready;

static lv_color_t c(uint32_t hex) { return lv_color_hex(hex); }

static void styles_init(void)
{
    if (s_styles_ready) return;
    lv_style_init(&s_style_card);
    lv_style_set_bg_color(&s_style_card, c(COL_CARD));
    lv_style_set_bg_opa(&s_style_card, LV_OPA_COVER);
    lv_style_set_radius(&s_style_card, 20);
    lv_style_set_border_width(&s_style_card, 1);
    lv_style_set_border_color(&s_style_card, c(COL_LINE));
    lv_style_set_pad_all(&s_style_card, 10);

    lv_style_init(&s_style_btn);
    lv_style_set_radius(&s_style_btn, LV_RADIUS_CIRCLE);
    lv_style_set_bg_color(&s_style_btn, c(COL_PERSIAN));
    lv_style_set_text_color(&s_style_btn, lv_color_white());
    lv_style_set_shadow_width(&s_style_btn, 0);
    s_styles_ready = true;
}

static lv_obj_t *base_screen(void)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(scr, c(COL_WHITE), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    return scr;
}

static lv_obj_t *mk_label(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, c(color), 0);
    return l;
}

static lv_obj_t *mk_card(lv_obj_t *parent, int w, int h)
{
    lv_obj_t *card = lv_obj_create(parent);
    lv_obj_remove_style_all(card);
    lv_obj_add_style(card, &s_style_card, 0);
    lv_obj_set_size(card, w, h);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    return card;
}

static void back_event(lv_event_t *e)
{
    (void)e;
    axt_ui_show_screen(AXT_SCREEN_HOME);
}

static void title(lv_obj_t *scr, const char *text)
{
    lv_obj_t *l = mk_label(scr, text, &lv_font_montserrat_20, COL_INK);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, 36);
}

/* ---------- Pantalla principal ---------- */

static void help_clicked(lv_event_t *e)
{
    (void)e;
    axt_ui_show_screen(AXT_SCREEN_HELP);
}

static void health_clicked(lv_event_t *e)
{
    (void)e;
    axt_ui_show_screen(AXT_SCREEN_HEALTH);
}

static void protection_clicked(lv_event_t *e)
{
    (void)e;
    axt_ui_show_screen(AXT_SCREEN_PROTECTION);
}

static void settings_clicked(lv_event_t *e)
{
    (void)e;
    axt_ui_show_screen(AXT_SCREEN_SETTINGS);
}

static void build_home(void)
{
    lv_obj_t *scr = base_screen();
    s_scr[AXT_SCREEN_HOME] = scr;

    s_time = mk_label(scr, "--:--", &lv_font_montserrat_20, COL_INK);
    lv_obj_align(s_time, LV_ALIGN_TOP_MID, 0, 30);

    s_conn = mk_label(scr, LV_SYMBOL_BLUETOOTH " " LV_SYMBOL_WIFI, &lv_font_montserrat_14, COL_MUTED);
    lv_obj_align(s_conn, LV_ALIGN_TOP_LEFT, 40, 34);

    s_batt = mk_label(scr, LV_SYMBOL_BATTERY_3 " --%", &lv_font_montserrat_14, COL_MUTED);
    lv_obj_align(s_batt, LV_ALIGN_TOP_RIGHT, -34, 34);

    lv_obj_t *logo = lv_img_create(scr);
    lv_img_set_src(logo, &axt_logo);
    lv_obj_align(logo, LV_ALIGN_TOP_MID, 0, 62);

    lv_obj_t *name = mk_label(scr, "AxTarget Care", &lv_font_montserrat_20, COL_INK);
    lv_obj_align(name, LV_ALIGN_TOP_MID, 0, 158);

    lv_obj_t *pill = lv_obj_create(scr);
    lv_obj_remove_style_all(pill);
    lv_obj_set_style_bg_color(pill, c(COL_GREEN), 0);
    lv_obj_set_style_bg_opa(pill, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(pill, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_size(pill, 168, 30);
    lv_obj_align(pill, LV_ALIGN_TOP_MID, 0, 192);
    lv_obj_clear_flag(pill, LV_OBJ_FLAG_SCROLLABLE);
    s_pill = pill;
    s_pill_text = mk_label(pill, "Protección activa", &lv_font_montserrat_14, 0xFFFFFF);
    lv_obj_center(s_pill_text);
    lv_obj_add_flag(pill, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(pill, protection_clicked, LV_EVENT_CLICKED, NULL);

    lv_obj_t *bpm_card = mk_card(scr, 150, 84);
    lv_obj_align(bpm_card, LV_ALIGN_TOP_MID, -80, 232);
    s_home_bpm = mk_label(bpm_card, "--", &lv_font_montserrat_28, COL_INK);
    lv_obj_align(s_home_bpm, LV_ALIGN_TOP_MID, 0, 2);
    lv_obj_t *bpm_tag = mk_label(bpm_card, "ppm", &lv_font_montserrat_14, COL_MUTED);
    lv_obj_align(bpm_tag, LV_ALIGN_BOTTOM_MID, 0, 0);

    lv_obj_t *spo2_card = mk_card(scr, 150, 84);
    lv_obj_align(spo2_card, LV_ALIGN_TOP_MID, 80, 232);
    s_home_spo2 = mk_label(spo2_card, "--", &lv_font_montserrat_28, COL_PERSIAN);
    lv_obj_align(s_home_spo2, LV_ALIGN_TOP_MID, 0, 2);
    lv_obj_t *spo2_tag = mk_label(spo2_card, "SpO₂ %", &lv_font_montserrat_14, COL_MUTED);
    lv_obj_align(spo2_tag, LV_ALIGN_BOTTOM_MID, 0, 0);

    s_home_voice = mk_label(scr, "voz: sin datos", &lv_font_montserrat_14, COL_MUTED);
    lv_obj_align(s_home_voice, LV_ALIGN_TOP_MID, 0, 322);

    lv_obj_t *help = lv_btn_create(scr);
    lv_obj_add_style(help, &s_style_btn, 0);
    lv_obj_set_style_bg_color(help, c(COL_RED), 0);
    lv_obj_set_size(help, 96, 96);
    lv_obj_align(help, LV_ALIGN_BOTTOM_MID, 0, -18);
    lv_obj_add_event_cb(help, help_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_t *help_l = mk_label(help, "Ayuda", &lv_font_montserrat_20, 0xFFFFFF);
    lv_obj_center(help_l);

    /* Accesos a las demás pantallas desde los iconos del borde inferior. */
    lv_obj_t *health = lv_btn_create(scr);
    lv_obj_remove_style_all(health);
    lv_obj_set_size(health, 64, 64);
    lv_obj_align(health, LV_ALIGN_BOTTOM_LEFT, 18, -22);
    lv_obj_add_event_cb(health, health_clicked, LV_EVENT_CLICKED, NULL);
    lv_obj_t *h = mk_label(health, "Salud", &lv_font_montserrat_14, COL_PERSIAN);
    lv_obj_center(h);

    lv_obj_t *settings = lv_btn_create(scr);
    lv_obj_remove_style_all(settings);
    lv_obj_set_size(settings, 64, 64);
    lv_obj_align(settings, LV_ALIGN_BOTTOM_RIGHT, -18, -22);
    lv_obj_t *g = mk_label(settings, LV_SYMBOL_SETTINGS "\nAjustes", &lv_font_montserrat_14, COL_MUTED);
    lv_obj_set_style_text_align(g, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(g);
    lv_obj_add_event_cb(settings, settings_clicked, LV_EVENT_CLICKED, NULL);
}

/* ---------- Salud ---------- */

static void build_health(void)
{
    lv_obj_t *scr = base_screen();
    s_scr[AXT_SCREEN_HEALTH] = scr;
    title(scr, "Salud");

    lv_obj_t *bpm_card = mk_card(scr, 300, 96);
    lv_obj_align(bpm_card, LV_ALIGN_TOP_MID, 0, 74);
    s_health_bpm = mk_label(bpm_card, "--", &lv_font_montserrat_48, COL_INK);
    lv_obj_align(s_health_bpm, LV_ALIGN_LEFT_MID, 22, -4);
    lv_obj_t *u = mk_label(bpm_card, "ppm", &lv_font_montserrat_14, COL_MUTED);
    lv_obj_align(u, LV_ALIGN_LEFT_MID, 22, 32);
    s_health_spo2 = mk_label(bpm_card, "SpO₂ --%", &lv_font_montserrat_20, COL_PERSIAN);
    lv_obj_align(s_health_spo2, LV_ALIGN_RIGHT_MID, -22, 0);

    s_chart = lv_chart_create(scr);
    lv_obj_set_size(s_chart, 320, 116);
    lv_obj_align(s_chart, LV_ALIGN_TOP_MID, 0, 186);
    lv_chart_set_type(s_chart, LV_CHART_TYPE_LINE);
    lv_chart_set_point_count(s_chart, 60);
    lv_chart_set_range(s_chart, LV_CHART_AXIS_PRIMARY_Y, 40, 150);
    lv_chart_set_div_line_count(s_chart, 4, 6);
    lv_obj_set_style_bg_opa(s_chart, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_chart, 0, 0);
    lv_obj_set_style_line_color(s_chart, c(COL_LINE), LV_PART_MAIN);
    lv_obj_set_style_size(s_chart, 0, LV_PART_INDICATOR);
    s_chart_series = lv_chart_add_series(s_chart, c(COL_PERSIAN), LV_CHART_AXIS_PRIMARY_Y);
    lv_chart_set_all_value(s_chart, s_chart_series, LV_CHART_POINT_NONE);

    s_health_quality = mk_label(scr, "Calidad --", &lv_font_montserrat_14, COL_MUTED);
    lv_obj_align(s_health_quality, LV_ALIGN_TOP_MID, 0, 314);

    s_health_note = mk_label(scr, "Medición orientativa, no sustituye\nun dispositivo médico.",
                             &lv_font_montserrat_14, COL_MUTED);
    lv_obj_set_style_text_align(s_health_note, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(s_health_note, LV_ALIGN_BOTTOM_MID, 0, -30);
}

/* ---------- Protección ---------- */

static void fall_switch_cb(lv_event_t *e)
{
    lv_obj_t *sw = lv_event_get_target(e);
    if (s_cb.on_fall_toggle) s_cb.on_fall_toggle(lv_obj_has_state(sw, LV_STATE_CHECKED));
}

static void calibrate_cb(lv_event_t *e)
{
    (void)e;
    if (s_cb.on_calibrate) s_cb.on_calibrate();
}

static void build_protection(void)
{
    lv_obj_t *scr = base_screen();
    s_scr[AXT_SCREEN_PROTECTION] = scr;
    title(scr, "Protección");

    lv_obj_t *row = mk_card(scr, 320, 66);
    lv_obj_align(row, LV_ALIGN_TOP_MID, 0, 74);
    lv_obj_t *l = mk_label(row, "Detección de caídas", &lv_font_montserrat_14, COL_INK);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 4, -8);
    lv_obj_t *sub = mk_label(row, "Acelerómetro QMI8658", &lv_font_montserrat_14, COL_MUTED);
    lv_obj_align(sub, LV_ALIGN_LEFT_MID, 4, 14);
    s_fall_switch = lv_switch_create(row);
    lv_obj_set_size(s_fall_switch, 46, 26);
    lv_obj_align(s_fall_switch, LV_ALIGN_RIGHT_MID, -4, 0);
    lv_obj_add_state(s_fall_switch, LV_STATE_CHECKED);
    lv_obj_add_event_cb(s_fall_switch, fall_switch_cb, LV_EVENT_VALUE_CHANGED, NULL);

    lv_obj_t *count = mk_card(scr, 320, 54);
    lv_obj_align(count, LV_ALIGN_TOP_MID, 0, 148);
    lv_obj_t *cl = mk_label(count, "Caídas registradas", &lv_font_montserrat_14, COL_MUTED);
    lv_obj_align(cl, LV_ALIGN_LEFT_MID, 4, 0);
    s_fall_count = mk_label(count, "0", &lv_font_montserrat_20, COL_INK);
    lv_obj_align(s_fall_count, LV_ALIGN_RIGHT_MID, -6, 0);

    lv_obj_t *ev_card = mk_card(scr, 320, 132);
    lv_obj_align(ev_card, LV_ALIGN_TOP_MID, 0, 210);
    lv_obj_t *ev_title = mk_label(ev_card, "Últimos eventos", &lv_font_montserrat_14, COL_MUTED);
    lv_obj_align(ev_title, LV_ALIGN_TOP_LEFT, 4, 0);
    for (int i = 0; i < 3; i++) {
        s_event_labels[i] = mk_label(ev_card, "-", &lv_font_montserrat_14, COL_INK);
        lv_obj_align(s_event_labels[i], LV_ALIGN_TOP_LEFT, 4, 26 + i * 30);
    }

    lv_obj_t *cal = lv_btn_create(scr);
    lv_obj_add_style(cal, &s_style_btn, 0);
    lv_obj_set_size(cal, 210, 44);
    lv_obj_align(cal, LV_ALIGN_BOTTOM_MID, 0, -26);
    lv_obj_add_event_cb(cal, calibrate_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *cal_l = mk_label(cal, "Calibrar giroscopio", &lv_font_montserrat_14, 0xFFFFFF);
    lv_obj_center(cal_l);
}

/* ---------- Solicitar ayuda ---------- */

static uint32_t s_help_press_tick;

static void help_pressed_cb(lv_event_t *e)
{
    (void)e;
    s_help_press_tick = lv_tick_get();
}

static void help_released_cb(lv_event_t *e)
{
    lv_obj_t *l = lv_event_get_user_data(e);
    if (s_help_press_tick != 0 && lv_tick_elaps(s_help_press_tick) >= 1500) {
        if (s_cb.on_help_request) s_cb.on_help_request();
        if (l) lv_label_set_text(l, "Aviso enviado");
    }
    s_help_press_tick = 0;
}

static void build_help(void)
{
    lv_obj_t *scr = base_screen();
    s_scr[AXT_SCREEN_HELP] = scr;
    title(scr, "Solicitar ayuda");

    lv_obj_t *info = mk_label(scr, "Mantén pulsado para avisar\na tus contactos.", &lv_font_montserrat_14,
                              COL_MUTED);
    lv_obj_set_style_text_align(info, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(info, LV_ALIGN_TOP_MID, 0, 74);

    lv_obj_t *btn = lv_btn_create(scr);
    lv_obj_add_style(btn, &s_style_btn, 0);
    lv_obj_set_style_bg_color(btn, c(COL_RED), 0);
    lv_obj_set_size(btn, 172, 172);
    lv_obj_align(btn, LV_ALIGN_CENTER, 0, 6);
    lv_obj_t *l = mk_label(btn, "MANTÉN\n2 s", &lv_font_montserrat_28, 0xFFFFFF);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(l);
    lv_obj_add_event_cb(btn, help_pressed_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(btn, help_released_cb, LV_EVENT_RELEASED, l);

    lv_obj_t *cancel = lv_btn_create(scr);
    lv_obj_add_style(cancel, &s_style_btn, 0);
    lv_obj_set_style_bg_opa(cancel, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(cancel, 1, 0);
    lv_obj_set_style_border_color(cancel, c(COL_LINE), 0);
    lv_obj_set_size(cancel, 160, 40);
    lv_obj_align(cancel, LV_ALIGN_BOTTOM_MID, 0, -24);
    lv_obj_add_event_cb(cancel, back_event, LV_EVENT_CLICKED, NULL);
    lv_obj_t *cl = mk_label(cancel, "Volver", &lv_font_montserrat_14, COL_MUTED);
    lv_obj_center(cl);
}

/* ---------- Alerta de caída ---------- */

static void alert_cancel_cb(lv_event_t *e)
{
    (void)e;
    if (s_cb.on_alert_cancel) s_cb.on_alert_cancel();
}

static void alert_send_cb(lv_event_t *e)
{
    (void)e;
    if (s_cb.on_alert_send_now) s_cb.on_alert_send_now();
}

static void alert_tick(lv_timer_t *t)
{
    (void)t;
    if (!s_alert_visible) return;
    if (s_countdown > 0) s_countdown--;
    if (s_alert_count) {
        char buf[8];
        snprintf(buf, sizeof(buf), "%lu", (unsigned long)s_countdown);
        lv_label_set_text(s_alert_count, buf);
    }
    if (s_countdown == 0) {
        if (s_cb.on_alert_send_now) s_cb.on_alert_send_now();
        axt_ui_hide_alert();
    }
}

static void build_alert(void)
{
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(scr, c(COL_RED), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    s_scr[AXT_SCREEN_ALERT] = scr;

    lv_obj_t *q = mk_label(scr, "¿Estás bien?", &lv_font_montserrat_28, 0xFFFFFF);
    lv_obj_align(q, LV_ALIGN_TOP_MID, 0, 62);

    s_alert_count = mk_label(scr, "20", &lv_font_montserrat_48, 0xFFFFFF);
    lv_obj_align(s_alert_count, LV_ALIGN_TOP_MID, 0, 112);

    s_alert_hint = mk_label(scr, "Se avisará a tus contactos", &lv_font_montserrat_14, 0xFFFFFF);
    lv_obj_align(s_alert_hint, LV_ALIGN_TOP_MID, 0, 186);

    lv_obj_t *ok = lv_btn_create(scr);
    lv_obj_remove_style_all(ok);
    lv_obj_set_style_bg_color(ok, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(ok, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(ok, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_size(ok, 230, 62);
    lv_obj_align(ok, LV_ALIGN_TOP_MID, 0, 226);
    lv_obj_add_event_cb(ok, alert_cancel_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *ok_l = mk_label(ok, "Estoy bien", &lv_font_montserrat_20, COL_INK);
    lv_obj_center(ok_l);

    lv_obj_t *send = lv_btn_create(scr);
    lv_obj_remove_style_all(send);
    lv_obj_set_style_bg_opa(send, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(send, 2, 0);
    lv_obj_set_style_border_color(send, lv_color_white(), 0);
    lv_obj_set_style_radius(send, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_size(send, 230, 54);
    lv_obj_align(send, LV_ALIGN_TOP_MID, 0, 302);
    lv_obj_add_event_cb(send, alert_send_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_t *send_l = mk_label(send, "Enviar alerta ahora", &lv_font_montserrat_14, 0xFFFFFF);
    lv_obj_center(send_l);

    s_alert_timer = lv_timer_create(alert_tick, 1000, NULL);
    lv_timer_pause(s_alert_timer);
}

/* ---------- Configuración ---------- */

static void bright_cb(lv_event_t *e)
{
    lv_obj_t *sl = lv_event_get_target(e);
    uint8_t v = (uint8_t)lv_slider_get_value(sl);
    axt_backlight_set(v);
    if (s_cb.on_brightness) s_cb.on_brightness(v);
}

static void volume_cb(lv_event_t *e)
{
    lv_obj_t *sl = lv_event_get_target(e);
    if (s_cb.on_volume) s_cb.on_volume((uint8_t)lv_slider_get_value(sl));
}

static void threshold_cb(lv_event_t *e)
{
    lv_obj_t *sl = lv_event_get_target(e);
    if (s_cb.on_voice_threshold) s_cb.on_voice_threshold((uint8_t)lv_slider_get_value(sl));
}

static void voice_switch_cb(lv_event_t *e)
{
    lv_obj_t *sw = lv_event_get_target(e);
    if (s_cb.on_voice_toggle) s_cb.on_voice_toggle(lv_obj_has_state(sw, LV_STATE_CHECKED));
}

static void tz_cb(lv_event_t *e)
{
    int delta = (int)(intptr_t)lv_event_get_user_data(e);
    s_tz_min = (int16_t)(s_tz_min + delta * 30);
    if (s_tz_min < -720) s_tz_min = -720;
    if (s_tz_min > 840) s_tz_min = 840;
    if (s_settings_tz) {
        char buf[24];
        snprintf(buf, sizeof(buf), "UTC%+d:%02d", s_tz_min / 60, abs(s_tz_min % 60));
        lv_label_set_text(s_settings_tz, buf);
    }
    if (s_cb.on_tz_offset) s_cb.on_tz_offset(s_tz_min);
}

static lv_obj_t *settings_slider(lv_obj_t *scr, int y, int min, int max, int value, lv_event_cb_t cb,
                                 const char *caption)
{
    lv_obj_t *l = mk_label(scr, caption, &lv_font_montserrat_14, COL_INK);
    lv_obj_align(l, LV_ALIGN_TOP_LEFT, 40, y);
    lv_obj_t *sl = lv_slider_create(scr);
    lv_obj_set_width(sl, 250);
    lv_obj_align(sl, LV_ALIGN_TOP_MID, 0, y + 26);
    lv_slider_set_range(sl, min, max);
    lv_slider_set_value(sl, value, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(sl, c(COL_PERSIAN), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sl, c(COL_PERSIAN), LV_PART_KNOB);
    lv_obj_add_event_cb(sl, cb, LV_EVENT_VALUE_CHANGED, NULL);
    return sl;
}

static void build_settings(void)
{
    lv_obj_t *scr = base_screen();
    lv_obj_add_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    s_scr[AXT_SCREEN_SETTINGS] = scr;
    title(scr, "Configuración");

    s_bright_slider = settings_slider(scr, 74, 10, 100, 70, bright_cb, "Brillo de pantalla");
    s_volume_slider = settings_slider(scr, 136, 0, 100, 70, volume_cb, "Volumen de alertas");

    lv_obj_t *vrow = mk_label(scr, "Detección de voz", &lv_font_montserrat_14, COL_INK);
    lv_obj_align(vrow, LV_ALIGN_TOP_LEFT, 40, 200);
    s_voice_switch = lv_switch_create(scr);
    lv_obj_set_size(s_voice_switch, 46, 26);
    lv_obj_align(s_voice_switch, LV_ALIGN_TOP_RIGHT, -40, 196);
    lv_obj_add_event_cb(s_voice_switch, voice_switch_cb, LV_EVENT_VALUE_CHANGED, NULL);

    s_threshold_slider = settings_slider(scr, 240, 50, 95, 75, threshold_cb, "Umbral de confianza (%)");

    lv_obj_t *tzl = mk_label(scr, "Zona horaria", &lv_font_montserrat_14, COL_INK);
    lv_obj_align(tzl, LV_ALIGN_TOP_LEFT, 40, 306);
    s_settings_tz = mk_label(scr, "UTC-6:00", &lv_font_montserrat_14, COL_MUTED);
    lv_obj_align(s_settings_tz, LV_ALIGN_TOP_MID, 0, 306);
    lv_obj_t *minus = lv_btn_create(scr);
    lv_obj_set_size(minus, 40, 36);
    lv_obj_align(minus, LV_ALIGN_TOP_MID, -110, 300);
    lv_obj_add_event_cb(minus, tz_cb, LV_EVENT_CLICKED, (void *)(intptr_t)-1);
    lv_obj_t *ml = mk_label(minus, "-", &lv_font_montserrat_20, 0xFFFFFF);
    lv_obj_center(ml);
    lv_obj_t *plus = lv_btn_create(scr);
    lv_obj_set_size(plus, 40, 36);
    lv_obj_align(plus, LV_ALIGN_TOP_MID, 110, 300);
    lv_obj_add_event_cb(plus, tz_cb, LV_EVENT_CLICKED, (void *)(intptr_t)1);
    lv_obj_t *pl = mk_label(plus, "+", &lv_font_montserrat_20, 0xFFFFFF);
    lv_obj_center(pl);

    lv_obj_t *info = mk_card(scr, 320, 104);
    lv_obj_align(info, LV_ALIGN_TOP_MID, 0, 350);
    s_settings_ssid = mk_label(info, "Wi-Fi: sin configurar", &lv_font_montserrat_14, COL_INK);
    lv_obj_align(s_settings_ssid, LV_ALIGN_TOP_LEFT, 4, 0);
    s_settings_ip = mk_label(info, "IP: 0.0.0.0", &lv_font_montserrat_14, COL_MUTED);
    lv_obj_align(s_settings_ip, LV_ALIGN_TOP_LEFT, 4, 26);
    s_settings_fp = mk_label(info, "Huella: --", &lv_font_montserrat_14, COL_MUTED);
    lv_obj_align(s_settings_fp, LV_ALIGN_TOP_LEFT, 4, 52);
}

/* ---------- API ---------- */

esp_err_t axt_ui_init(const axt_ui_callbacks_t *callbacks)
{
    if (callbacks) s_cb = *callbacks;
    if (!axt_display_lock(1000)) return ESP_ERR_TIMEOUT;
    styles_init();
    build_home();
    build_health();
    build_protection();
    build_help();
    build_alert();
    build_settings();

    lv_scr_load(s_scr[AXT_SCREEN_HOME]);
    axt_display_unlock();
    return ESP_OK;
}

static void fmt_time(int64_t epoch_s, int16_t tz_min, char *out, size_t len)
{
    if (epoch_s < 100000) {
        snprintf(out, len, "--:--");
        return;
    }
    int64_t local = epoch_s + (int64_t)tz_min * 60;
    int hh = (int)((local / 3600) % 24);
    int mm = (int)((local / 60) % 60);
    snprintf(out, len, "%02d:%02d", hh, mm);
}

void axt_ui_update(const axt_ui_state_t *state)
{
    if (state == NULL) return;
    if (!axt_display_lock(200)) return;
    s_state = *state;

    char buf[48];
    if (s_time) {
        fmt_time(state->epoch_s, s_tz_min, buf, sizeof(buf));
        lv_label_set_text(s_time, buf);
    }
    if (s_batt) {
        snprintf(buf, sizeof(buf), "%s %u%%", state->battery > 60 ? LV_SYMBOL_BATTERY_FULL :
                 state->battery > 30 ? LV_SYMBOL_BATTERY_2 : LV_SYMBOL_BATTERY_1,
                 (unsigned)state->battery);
        lv_label_set_text(s_batt, buf);
    }
    if (s_conn) {
        lv_label_set_text(s_conn, state->ble ? LV_SYMBOL_BLUETOOTH : LV_SYMBOL_CLOSE);
        lv_obj_set_style_text_color(s_conn, c(state->ble ? COL_PERSIAN : COL_MUTED), 0);
    }
    if (s_home_bpm) {
        if (state->bpm > 0) snprintf(buf, sizeof(buf), "%d", state->bpm);
        else snprintf(buf, sizeof(buf), "--");
        lv_label_set_text(s_home_bpm, buf);
    }
    if (s_home_spo2) {
        if (state->spo2 > 0) snprintf(buf, sizeof(buf), "%d", state->spo2);
        else snprintf(buf, sizeof(buf), "--");
        lv_label_set_text(s_home_spo2, buf);
    }
    if (s_pill_text) {
        lv_label_set_text(s_pill_text, state->monitoring ? "Protección activa" : "Protección pausada");
    }
    if (s_pill) {
        lv_obj_set_style_bg_color(s_pill, c(state->monitoring ? COL_GREEN : COL_GOLD), 0);
    }
    if (s_home_voice) {
        if (!state->voice_enabled) {
            lv_label_set_text(s_home_voice, "voz: desactivada");
        } else {
            snprintf(buf, sizeof(buf), "voz: %s %u%%", axt_voice_class_name(state->voice_cls),
                     (unsigned)(state->voice_conf / 10));
            lv_label_set_text(s_home_voice, buf);
        }
    }
    if (s_health_bpm) {
        if (state->bpm > 0) snprintf(buf, sizeof(buf), "%d", state->bpm);
        else snprintf(buf, sizeof(buf), "--");
        lv_label_set_text(s_health_bpm, buf);
    }
    if (s_health_spo2) {
        if (state->spo2 > 0) snprintf(buf, sizeof(buf), "SpO₂ %d%%", state->spo2);
        else snprintf(buf, sizeof(buf), "SpO₂ --%%");
        lv_label_set_text(s_health_spo2, buf);
    }
    if (s_health_quality) {
        snprintf(buf, sizeof(buf), "Calidad %u%% · sensor %s", (unsigned)state->quality,
                 state->sensor_ok ? "OK" : "sin respuesta");
        lv_label_set_text(s_health_quality, buf);
    }
    if (s_chart && state->bpm > 0) {
        lv_chart_set_next_value(s_chart, s_chart_series, state->bpm);
    }
    if (s_fall_count) {
        snprintf(buf, sizeof(buf), "%lu", (unsigned long)state->fall_count);
        lv_label_set_text(s_fall_count, buf);
    }
    if (s_fall_switch) {
        if (state->fall_enabled) lv_obj_add_state(s_fall_switch, LV_STATE_CHECKED);
        else lv_obj_clear_state(s_fall_switch, LV_STATE_CHECKED);
    }
    if (s_voice_switch) {
        if (state->voice_enabled) lv_obj_add_state(s_voice_switch, LV_STATE_CHECKED);
        else lv_obj_clear_state(s_voice_switch, LV_STATE_CHECKED);
    }
    for (int i = 0; i < 3; i++) {
        axt_event_t ev;
        if (s_event_labels[i] && axt_events_get(i, &ev)) {
            snprintf(buf, sizeof(buf), "%s · %02d:%02d", axt_event_type_name(ev.type),
                     (int)((ev.epoch_s / 3600) % 24), (int)((ev.epoch_s / 60) % 60));
            lv_label_set_text(s_event_labels[i], buf);
        }
    }
    if (s_settings_ip) {
        snprintf(buf, sizeof(buf), "IP: %s", state->net_ip);
        lv_label_set_text(s_settings_ip, buf);
    }
    if (s_settings_fp) {
        snprintf(buf, sizeof(buf), "Huella: %s…", state->fingerprint);
        lv_label_set_text(s_settings_fp, buf);
    }
    axt_display_unlock();
}

void axt_ui_show_screen(axt_screen_t screen)
{
    if (screen >= 6) return;
    if (screen == AXT_SCREEN_ALERT) {
        axt_ui_show_alert();
        return;
    }
    if (!axt_display_lock(500)) return;
    lv_scr_load_anim(s_scr[screen], LV_SCR_LOAD_ANIM_FADE_ON, 180, 0, false);
    axt_display_unlock();
}

void axt_ui_show_alert(void)
{
    if (!axt_display_lock(500)) return;
    s_countdown = 20;
    s_alert_visible = true;
    if (s_alert_count) lv_label_set_text(s_alert_count, "20");
    if (s_alert_hint) lv_label_set_text(s_alert_hint, "Se avisará a tus contactos");
    if (s_alert_timer) lv_timer_resume(s_alert_timer);
    lv_scr_load_anim(s_scr[AXT_SCREEN_ALERT], LV_SCR_LOAD_ANIM_MOVE_TOP, 200, 0, false);
    axt_display_unlock();
}

void axt_ui_hide_alert(void)
{
    if (!axt_display_lock(500)) return;
    s_alert_visible = false;
    if (s_alert_timer) lv_timer_pause(s_alert_timer);
    lv_scr_load_anim(s_scr[AXT_SCREEN_HOME], LV_SCR_LOAD_ANIM_FADE_ON, 200, 0, false);
    axt_display_unlock();
}

bool axt_ui_alert_visible(void) { return s_alert_visible; }
uint32_t axt_ui_countdown(void) { return s_countdown; }

void axt_ui_set_settings(const void *settings)
{
    const axt_settings_t *st = (const axt_settings_t *)settings;
    if (st == NULL) return;
    if (!axt_display_lock(300)) return;
    s_tz_min = st->tz_offset_min;
    if (s_bright_slider) lv_slider_set_value(s_bright_slider, st->brightness, LV_ANIM_OFF);
    if (s_volume_slider) lv_slider_set_value(s_volume_slider, st->volume, LV_ANIM_OFF);
    if (s_threshold_slider) lv_slider_set_value(s_threshold_slider, st->voice_threshold, LV_ANIM_OFF);
    if (s_settings_tz) {
        char buf[24];
        snprintf(buf, sizeof(buf), "UTC%+d:%02d", st->tz_offset_min / 60, abs(st->tz_offset_min % 60));
        lv_label_set_text(s_settings_tz, buf);
    }
    if (s_settings_ssid) {
        char buf[48];
        snprintf(buf, sizeof(buf), "Wi-Fi: %s", st->wifi_ssid[0] ? st->wifi_ssid : "sin configurar");
        lv_label_set_text(s_settings_ssid, buf);
    }
    axt_display_unlock();
}
