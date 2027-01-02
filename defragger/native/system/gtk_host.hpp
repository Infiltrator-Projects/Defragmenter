// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "interface.hpp"
#include <gtk/gtk.h>
#include <string>

namespace defragger::ui {
inline GtkWidget *window(const char *title, int width, int height) {
    static const intuition::WindowHost host{
        sizeof(intuition::WindowHost),
        [](void *) -> void * { return gtk_window_new(GTK_WINDOW_TOPLEVEL); },
        [](void *w, const char *s) { gtk_window_set_title(GTK_WINDOW(w), s); },
        [](void *w, void *p) { gtk_window_set_transient_for(GTK_WINDOW(w), GTK_WINDOW(p)); },
        [](void *w, bool b) { gtk_window_set_destroy_with_parent(GTK_WINDOW(w), b); },
        [](void *w, bool b) { gtk_window_set_modal(GTK_WINDOW(w), b); },
        [](void *w, bool b) { gtk_window_set_resizable(GTK_WINDOW(w), b); },
        [](void *w, int x, int y) { gtk_window_set_default_size(GTK_WINDOW(w), x, y); }
    };
    const intuition::WindowTags tags{nullptr, nullptr, title, width, height, false, false, true};
    auto *w = static_cast<GtkWidget *>(libraries().OpenWindowTagList(&host, &tags));
    if (!w) throw std::runtime_error("Intuition could not open the window.");
    return w;
}

inline GtkWidget *gadget(gadtools::Kind kind, const char *text = nullptr, int spacing = 0) {
    using gadtools::Kind;
    static const gadtools::Renderer renderer{
        [](const gadtools::Gadget &g) -> void * {
            switch (g.kind) {
            case Kind::Row: return gtk_box_new(GTK_ORIENTATION_HORIZONTAL, g.spacing);
            case Kind::Column: return gtk_box_new(GTK_ORIENTATION_VERTICAL, g.spacing);
            case Kind::Label: return gtk_label_new(g.text);
            case Kind::Button: return g.text ? gtk_button_new_with_label(g.text) : gtk_button_new();
            case Kind::Gauge: return gtk_progress_bar_new();
            default: return nullptr;
            }
        },
        [](void *parent, void *child, Kind) { gtk_container_add(GTK_CONTAINER(parent), GTK_WIDGET(child)); },
        [](void *button, void *first) { gtk_radio_button_join_group(GTK_RADIO_BUTTON(button), GTK_RADIO_BUTTON(first)); }
    };
    gadtools::Gadget spec{kind};
    spec.text = text;
    spec.spacing = spacing;
    auto *w = static_cast<GtkWidget *>(libraries().visual->CreateGadgetA(renderer, spec));
    if (!w) throw std::runtime_error("GadTools could not create a control.");
    return w;
}
inline GtkWidget *label(const char *text) { return gadget(gadtools::Kind::Label, text); }
inline GtkWidget *button(const char *text = nullptr) { return gadget(gadtools::Kind::Button, text); }
inline GtkWidget *box(GtkOrientation direction, int spacing) {
    return gadget(direction == GTK_ORIENTATION_HORIZONTAL ? gadtools::Kind::Row :
                  gadtools::Kind::Column, nullptr, spacing);
}

inline bool request(GtkWidget *owner, const char *title, const char *message, bool confirm) {
    static const intuition::RequestHost host{
        sizeof(intuition::RequestHost),
        [](const char *s) -> void * {
            return gtk_message_dialog_new(nullptr, GTK_DIALOG_MODAL, GTK_MESSAGE_WARNING,
                                          GTK_BUTTONS_NONE, "%s", s);
        },
        [](void *d, const char *s) { gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(d), "%s", s); },
        [](void *d, const char *const *labels, int, int initial) {
            for (int i = 0; labels[i]; ++i) gtk_dialog_add_button(GTK_DIALOG(d), labels[i], i);
            gtk_dialog_set_default_response(GTK_DIALOG(d), initial);
        },
        [](void *d, void *parent) {
            gtk_window_set_transient_for(GTK_WINDOW(d), GTK_WINDOW(parent));
            g_object_set(d, "message-type", GTK_MESSAGE_ERROR, nullptr);
            gtk_dialog_add_button(GTK_DIALOG(d), "Close", GTK_RESPONSE_CLOSE);
            (void)gtk_dialog_run(GTK_DIALOG(d));
        },
        [](void *d, void *parent, intuition::Response reply, void *data) {
            gtk_window_set_transient_for(GTK_WINDOW(d), GTK_WINDOW(parent));
            reply(gtk_dialog_run(GTK_DIALOG(d)), nullptr, data);
        },
        [](void *d) { gtk_widget_destroy(GTK_WIDGET(d)); }
    };
    const char *buttons[]{"Cancel", "Continue", nullptr};
    const intuition::EasyRequest spec{owner, title, message, confirm ? buttons : nullptr, 0, 0};
    auto &api = libraries();
    auto *q = api.BuildEasyRequestArgs(&host, &spec);
    if (!q) return false;
    bool accepted = false;
    const intuition::Response response = [](int answer, void *err, void *data) {
        *static_cast<bool *>(data) = !err && answer == 1;
    };
    const bool handled = api.SysReqHandler(q, confirm ? response : nullptr, &accepted);
    api.FreeSysRequest(q);
    return handled && accepted;
}

// The synchronous GTK host completes the request before returning to ASL.
// ASL owns the parent and dialog references until the reply is delivered.
inline std::string choose_image(GtkWidget *owner) {
    static const AslHost host{
        sizeof(AslHost),
        [](void *object) -> void * { return g_object_ref(object); },
        [](void *object) { g_object_unref(object); },
        [](const char *title, void *) -> void * {
            return g_object_ref_sink(gtk_file_chooser_dialog_new(title, nullptr, GTK_FILE_CHOOSER_ACTION_OPEN,
                "Cancel", GTK_RESPONSE_CANCEL, "Open", GTK_RESPONSE_ACCEPT, nullptr));
        },
        [](void *d, void *parent, AslDone done, void *data) {
            gtk_window_set_transient_for(GTK_WINDOW(d), GTK_WINDOW(parent));
            char *path = nullptr;
            const bool ok = gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_ACCEPT;
            if (ok) path = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(d));
            gtk_widget_destroy(GTK_WIDGET(d));
            done(data, path, ok && !path ? "Choose a local image." : nullptr);
            g_free(path);
        },
        [](void *, void *, AslDone done, void *data) { done(data, nullptr, "Choose an image file."); }
    };
    struct Result { std::string path, error; } result;
    const auto &api = libraries();
    if (!api.AslRequest) throw std::runtime_error("ASL.so is unavailable.");
    auto *q = api.AllocAslRequest(&host, ASL_OPEN, "Open filesystem image", owner, nullptr,
        [](void *data, const char *path, const char *error) {
            auto &value = *static_cast<Result *>(data);
            if (error) value.error = error;
            else if (path) value.path = path;
        }, &result);
    if (!q) throw std::runtime_error("ASL could not create the file requester.");
    const int status = api.AslRequest(q, nullptr, 0);
    api.FreeAslRequest(q);
    if (status != ASL_OK) throw std::runtime_error("ASL could not open the file requester.");
    if (!result.error.empty()) throw std::runtime_error(result.error);
    return result.path;
}
} // namespace defragger::ui
