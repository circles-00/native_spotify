#include "jam_ui.h"
#include "scene_layout_internal.h"
#include "dark_palette.h"
#include "builder_scene.h"

#include <string.h>

void scene_init(Scene *scene) {
    memset(scene, 0, sizeof(*scene));
    scene->home = true;
    scene->entrance = 1;
    scene->last_selected = -1;
    scene->player_bar_reveal = 1.0f;
}

static bool player_bar_hit(HitId id) {
    return id == HIT_PREVIOUS || id == HIT_PLAY || id == HIT_NEXT || id == HIT_SHUFFLE || id == HIT_REPEAT ||
           id == HIT_SEEK || id == HIT_MUTE || id == HIT_VOLUME || id == HIT_QUEUE || id == HIT_DEVICES ||
           id == HIT_LYRICS || id == HIT_MINI_PLAYER || id == HIT_PLAYER_LIKE || id == HIT_PLAYER_SONG ||
           id == HIT_PLAYER_ARTIST;
}

static bool player_bar_pinned(const Scene *scene) {
    if (scene->dragging == HIT_SEEK || scene->dragging == HIT_VOLUME) {
        return true;
    }

    if (scene->menu.open || scene->setup_popup || scene->confirm_remove_open || scene->playlist_picker_open ||
        scene->add_song_open || scene->credits_open || scene->share_open) {
        return true;
    }

    return scene->keyboard_focus && player_bar_hit(scene->focus);
}

bool scene_queued(const View *view, const char *id) {
    for (unsigned i = 0; i < view->queue.count && view->queue.first + i < view->queue.queued; ++i) {
        if (!strcmp(view->queue.items[i].id, id)) {
            return true;
        }
    }

    return false;
}

void scene_hover(Scene *scene, HitId target, uint64_t now) {
    if (scene->hot == target) {
        return;
    }

    if (scene->hot != HIT_NONE && scene->hover[scene->hot] > .25f) {
        scene->hover[scene->hot] = .25f;
    }

    scene->hot = target;

    if (target != HIT_NONE && scene->hover[target] < .65f) {
        scene->hover[target] = .65f;
    }

    if (!scene->animating) {
        scene->last_ms = now;
    }

    scene->animating = true;
}

bool scene_tick(Scene *scene, uint64_t now) {
    uint64_t elapsed = now > scene->last_ms ? now - scene->last_ms : 0;
    scene->last_ms = now;
    scene->damage = (Rect){0};
    scene->damage_full = false;

    if (elapsed > 64) {
        elapsed = 64;
    }

    if (scene->search_due && now >= scene->search_due) {
        scene->search_due = 0;

        if (!scene->login_screen && !scene->setup_popup && scene->query[0]) {
            scene_search(scene);
        }
    }

    builder_scene_tick(scene, now);

    if (scene->add_song_due && now >= scene->add_song_due) {
        scene->add_song_due = 0;
        app_rec_seed_search(scene->add_song_query, SEARCH_SONGS);
    }

    bool main_moving = scroll_tick(&scene->main_scroll, now);
    bool library_moving = scroll_tick(&scene->library_scroll, now);
    bool panel_moving = scroll_tick(&scene->panel_scroll, now);
    bool history_moving = scene->search_history_open && scroll_tick(&scene->search_history_scroll, now);
    bool credits_moving = scene->credits_open && scroll_tick(&scene->credits_scroll, now);
    bool refresh_moving = false;

    if (scene->refreshing || scene->refresh_spin > 0.0f) {
        const float two_pi = 6.2831853f;
        float next = scene->refresh_spin + ((float)elapsed / 1000.0f) * 5.2f;

        if (scene->refreshing) {
            while (next >= two_pi) {
                next -= two_pi;
            }

            scene->refresh_spin = next > 0.0f ? next : 0.01f;
            refresh_moving = true;
        } else if (next >= two_pi) {
            scene->refresh_spin = 0.0f;
        } else {
            scene->refresh_spin = next;
            refresh_moving = true;
        }
    }

    bool home_refresh_moving = false;

    if (scene->home_refreshing || scene->home_refresh_spin > 0.0f) {
        const float two_pi = 6.2831853f;
        float next = scene->home_refresh_spin + ((float)elapsed / 1000.0f) * 5.2f;

        if (scene->home_refreshing) {
            while (next >= two_pi) {
                next -= two_pi;
            }

            scene->home_refresh_spin = next > 0.0f ? next : 0.01f;
            home_refresh_moving = true;
        } else if (next >= two_pi) {
            scene->home_refresh_spin = 0.0f;
        } else {
            scene->home_refresh_spin = next;
            home_refresh_moving = true;
        }
    }

    bool play_moving = false;

    if (scene->play_preparing) {
        const float two_pi = 6.2831853f;
        float next = scene->play_spin + ((float)elapsed / 1000.0f) * 6.0f;

        while (next >= two_pi) {
            next -= two_pi;
        }

        scene->play_spin = next;
        play_moving = true;
    }

    bool bar_moving = false;

    if (scene->lyrics_fullscreen && scene->lyrics_hide_bar_enabled) {
        bool held = scene->player_bar_hover || player_bar_pinned(scene);
        bool waiting = scene->player_bar_hide_at != 0 && now < scene->player_bar_hide_at;

        if (held) {
            scene->player_bar_hide_at = 0;
        }

        if (held || waiting) {
            if (scene->player_bar_reveal < 1.0f) {
                scene->player_bar_reveal += (float)elapsed / 180.0f;

                if (scene->player_bar_reveal > 1.0f) {
                    scene->player_bar_reveal = 1.0f;
                }

                bar_moving = true;
            }

            if (waiting) {
                bar_moving = true;
            }
        } else if (scene->player_bar_reveal > 0.0f) {
            if (scene->player_bar_hide_at == 0) {
                scene->player_bar_hide_at = now + LYRICS_CHROME_IDLE_MS;
                bar_moving = true;
            } else {
                scene->player_bar_reveal -= (float)elapsed / 240.0f;

                if (scene->player_bar_reveal <= 0.0f) {
                    scene->player_bar_reveal = 0.0f;
                    scene->player_bar_hide_at = 0;
                } else {
                    bar_moving = true;
                }
            }
        } else {
            scene->player_bar_hide_at = 0;
        }
    } else {
        scene->player_bar_reveal = 1.0f;
        scene->player_bar_hide_at = 0;
    }

    bool volume_moving = false;
    float volume_target = scene_lyrics_volume_wanted(scene) ? 1.0f : 0.0f;

    if (scene->lyrics_volume_open != volume_target) {
        float step = (float)elapsed / 160.0f;

        if (volume_target > scene->lyrics_volume_open) {
            scene->lyrics_volume_open += step;

            if (scene->lyrics_volume_open > 1.0f) {
                scene->lyrics_volume_open = 1.0f;
            }
        } else {
            scene->lyrics_volume_open -= step;

            if (scene->lyrics_volume_open < 0.0f) {
                scene->lyrics_volume_open = 0.0f;
            }
        }

        volume_moving = scene->lyrics_volume_open != volume_target;
    }

    bool eq_moving = false;

    if (scene->eq_active) {
        scene->eq_phase += (float)elapsed / 1000.0f;

        if (scene->eq_phase > 1000.0f) {
            scene->eq_phase -= 1000.0f;
        }

        eq_moving = true;
    }

    bool lyric_moving = scene->lyric_animating;
    bool jam_moving = jam_ui_tick(scene, elapsed);

    bool global_moving = scene->intro_screen || scene->search_due != 0 || scene->builder_search_due != 0 ||
                         scene->add_song_due != 0 || scene->builder_loading || refresh_moving ||
                         home_refresh_moving || play_moving || bar_moving || volume_moving ||
                         lyric_moving || credits_moving || jam_moving;
    bool active = global_moving || eq_moving || main_moving || library_moving || panel_moving ||
                  history_moving;

    if (global_moving) {
        scene->damage_full = true;
    }

    if (main_moving) {
        scene_damage_union(&scene->damage, scene->content);
    }

    if (library_moving) {
        scene_damage_union(&scene->damage, scene->library_rows);
    }

    if (panel_moving) {
        scene_damage_union(&scene->damage, scene->side_panel);
    }

    if (history_moving) {
        scene_damage_union(&scene->damage, scene->search_history_panel);
    }

    if (library_moving) {
        scene->library_first = (unsigned)(scene->library_scroll.offset / LIBRARY_ROW_HEIGHT);
        app_library_viewport(scene->library_first);
    }

    if (panel_moving) {
        float row_h = scene->panel == PANEL_FRIENDS    ? FRIEND_ROW_HEIGHT
                      : scene->panel == PANEL_MESSAGES ? CHAT_ROW_HEIGHT
                                                       : QUEUE_ROW_HEIGHT;
        scene->panel_first = (unsigned)(scene->panel_scroll.offset / row_h);
    }

    if (main_moving && !scene->home &&
        !(scene->section == BROWSE_SEARCH && scene->search_filter == SEARCH_ALL) &&
        scene->main_row_height > 0 && scene->main_columns > 0) {
        float row_offset = scene->main_scroll.offset > scene->main_origin
                               ? scene->main_scroll.offset - scene->main_origin
                               : 0;
        scene->first_row = (unsigned)(row_offset / scene->main_row_height) * scene->main_columns;
        app_viewport(scene->first_row);
    }

    if (scene->home) {
        scene->home_scroll = scene->main_scroll.offset;
    }

    if (!scene->home && scene->section == BROWSE_SEARCH) {
        scene->search_scroll = scene->main_scroll.offset;
    }

    for (unsigned i = 1; i < HIT_COUNT; ++i) {
        float target = scene->hot == (HitId)i ? 1 : 0;
        float difference = target - scene->hover[i];

        if (difference > -.01f && difference < .01f) {
            scene->hover[i] = target;
            continue;
        }

        float step = target > scene->hover[i] ? (float)elapsed / 55.0f : (float)elapsed / 24.0f;
        scene->hover[i] = difference > 0 ? (difference <= step ? target : scene->hover[i] + step)
                                         : (-difference <= step ? target : scene->hover[i] - step);
        active = scene->hover[i] != target || active;
        Rect hit = scene->hits[i].rect;
        scene_damage_union(&scene->damage, (Rect){hit.x - 3.0f, hit.y - 3.0f, hit.w + 6.0f, hit.h + 6.0f});
    }

    if (eq_moving && scene->eq_damage.w > 0.0f && scene->eq_damage.h > 0.0f) {
        scene_damage_union(&scene->damage, scene->eq_damage);
    } else if (eq_moving && !global_moving && scene->damage.w <= 0.0f) {
        scene->damage_full = true;
    }

    if (!scene->damage_full && (scene->damage.w <= 0.0f || scene->damage.h <= 0.0f)) {
        scene->damage_full = true;
    }

    scene->animating = active;
    return active;
}

static bool is_spotify_made_for_you(const CatalogItem *item) {
    return item && !strcmp(item->owner_id, "spotify") &&
           (!strcmp(item->title, "Discover Weekly") || !strcmp(item->title, "Release Radar"));
}

const CatalogItem *scene_home_item(const View *view, unsigned index) {
    unsigned shelf = index / HOME_SHELF_COLUMNS;
    unsigned slot = index % HOME_SHELF_COLUMNS;

    if (shelf == 0) {
        return slot < view->custom_home_count ? &view->custom_home[slot] : NULL;
    }

    if (shelf == 1) {
        return slot < view->daily_mix_count ? &view->daily_mixes[slot] : NULL;
    }

    if (shelf == 2) {
        return slot < view->discover_mix_count ? &view->discover_mixes[slot] : NULL;
    }

    if (shelf == 3) {
        return slot < view->recommended_track_count ? &view->recommended_tracks[slot] : NULL;
    }

    if (shelf == 4) {
        unsigned shown = 0;

        for (unsigned i = 0; i < view->suggested_playlist_count; ++i) {
            const CatalogItem *item = &view->suggested_playlists[i];

            if (!is_spotify_made_for_you(item) && shown++ == slot) {
                return item;
            }
        }

        return NULL;
    }

    if (shelf == 5) {
        return slot < view->recent_count ? &view->recent[slot] : NULL;
    }

    if (shelf == 6) {
        const BrowsePage *playlists = &view->library[2];
        const CatalogItem *seen[4];
        unsigned featured = 0;

        for (unsigned i = 0; i < playlists->count; ++i) {
            const CatalogItem *item = &playlists->items[i];

            if (is_spotify_made_for_you(item)) {
                if (featured < 4) {
                    seen[featured] = item;
                }

                if (featured++ == slot) {
                    return item;
                }
            }
        }

        for (unsigned i = 0; i < view->suggested_playlist_count; ++i) {
            const CatalogItem *item = &view->suggested_playlists[i];

            if (!is_spotify_made_for_you(item)) {
                continue;
            }

            bool duplicate = false;

            for (unsigned j = 0; j < featured && j < 4; ++j) {
                if (!strcmp(seen[j]->id, item->id)) {
                    duplicate = true;
                    break;
                }
            }

            if (duplicate) {
                continue;
            }

            if (featured < 4) {
                seen[featured] = item;
            }

            if (featured++ == slot) {
                return item;
            }
        }

        return !featured && slot < playlists->count ? &playlists->items[slot] : NULL;
    }

    if (shelf == 7) {
        return slot < view->library[1].count ? &view->library[1].items[slot] : NULL;
    }

    return NULL;
}

bool scene_home_made_for_you(const View *view) {
    return is_spotify_made_for_you(scene_home_item(view, 6 * HOME_SHELF_COLUMNS));
}

const CatalogItem *scene_home_quick_item(const View *view, unsigned index) {
    if (index == 0) {
        return NULL;
    }

    return index - 1 < view->library[2].count ? &view->library[2].items[index - 1] : NULL;
}

void scene_scrollbars(Scene *scene, Canvas *canvas) {
    HitId bars[] = {HIT_SCROLL_MAIN, HIT_SCROLL_LIBRARY, HIT_SCROLL_PANEL};

    for (unsigned i = 0; i < 3; ++i) {
        HitId id = bars[i];

        if (!scene->hits[id].enabled || (id == HIT_SCROLL_MAIN && scene->panel != PANEL_NONE &&
                                         scene->content.x + scene->content.w > scene->side_panel.x)) {
            continue;
        }

        Rect thumb = scene->hits[id].rect;
        bool active = scene->dragging == id || scene->hot == id;
        Color color = active ? DARK_MUTED : color_mix(DARK_TRACK, DARK_OUTLINE, scene->hover[id]);
        bool fades = id == HIT_SCROLL_PANEL && scene->lyrics_fullscreen && scene->lyrics_hide_bar_enabled;

        if (fades) {
            color = color_fade(color, scene_chrome_reveal(scene));
        }

        canvas->box(canvas->context, thumb, thumb.w / 2, color);
    }
}
