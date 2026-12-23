#include "map_window.h"

#include "map_drawing.h"

#include <kf/platform/area_map.h>
#include <kf/platform/host.h>
#include <kf/renderer/picture_rect.h>

#include <algorithm>

namespace kf {
namespace {
using verdite::ui::Area;
using verdite::ui::Canvas;
using verdite::ui::Point;

constexpr const char *map_name = "map";

int map_pad_button() {
    const std::string &name = area_map_options().pad_button;
    return name.empty() ? -1 : SDL_GetGamepadButtonFromString(name.c_str());
}

std::string pad_button_label(int button) {
    switch (button) {
    case SDL_GAMEPAD_BUTTON_LEFT_STICK:
        return "L3";
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK:
        return "R3";
    case SDL_GAMEPAD_BUTTON_BACK:
        return "Select";
    default:
        return area_map_options().pad_button;
    }
}

class MapWindow final : public InterfaceWindow {
public:
    std::string_view name() const override { return map_name; }
    bool available() const override { return area_map_view().has_value(); }
    InputClaim claim() const override { return InputClaim::all; }
    int pad_button() const override { return map_pad_button(); }
    void input(const SDL_Event &event) override;
    void frame(verdite::ui::Screen &screen) override;
};

void MapWindow::input(const SDL_Event &event) {
    const bool escape = event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == SDL_SCANCODE_ESCAPE;
    const bool back = event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button == SDL_GAMEPAD_BUTTON_EAST;
    if (escape || back)
        close();
}

void MapWindow::frame(verdite::ui::Screen &screen) {
    const auto view = area_map_view();
    const auto place = host_picture_place();
    if (!view || !place) {
        close();
        return;
    }
    const Area picture{static_cast<float>(place->x), static_cast<float>(place->y), static_cast<float>(place->width),
                       static_cast<float>(place->height)};
    Canvas &canvas = screen.canvas(verdite::ui::Layer::Back);
    canvas.rect(picture, {0.03f, 0.035f, 0.04f, 0.55f}, verdite::ui::Fill::Solid);

    const float dp = screen.px_per_dp(), text = std::min(18 * dp, picture.height * 0.045f);
    const float margin = std::min(24 * dp, picture.height * 0.05f),
                header = std::min(text * 2.2f, picture.height * 0.1f);
    const float side = std::min(picture.width - 2 * margin, picture.height - 2 * (margin + header));
    const Area board{picture.x + (picture.width - side) / 2, picture.y + (picture.height - side) / 2, side, side};
    draw_map_board(canvas, board);
    const Area inside = map_inside_frame(board);
    constexpr AreaPlan::Box whole{0, 0, AreaPlan::side - 1, AreaPlan::side - 1};
    draw_map_plan(canvas, *view, map_fitted(view->plan.extent(view->layer).value_or(whole), inside, 22 * dp), inside);
    draw_map_frame(canvas, board);

    const std::string title =
        "Area " + std::to_string(view->region) + (view->layer == 0 ? ", lower floor" : ", upper floor");
    canvas.text({picture.x + margin, picture.y + margin * 0.6f}, interface_said(title), map_text_colour(), text);
    const int button = map_pad_button();
    const std::string hint =
        interface_said((button < 0 ? "" : pad_button_label(button) + " or ") + "G to close");
    const Point covers = canvas.text_size(hint, text);
    canvas.text({picture.x + (picture.width - covers.x) / 2, picture.y + picture.height - margin * 0.6f - covers.y},
                hint, map_dim_text_colour(), text);
}

class MinimapWindow final : public InterfaceWindow {
public:
    std::string_view name() const override { return "minimap"; }
    bool available() const override { return area_map_options().enabled; }
    InputClaim claim() const override { return InputClaim::none; }
    void frame(verdite::ui::Screen &screen) override;
};

void MinimapWindow::frame(verdite::ui::Screen &screen) {
    if (!available()) {
        close();
        return;
    }
    const auto view = area_map_view();
    const HostWindow window = host_window();
    const bool under_map =
        std::ranges::any_of(interface_windows(), [](const OpenWindow &open) { return open.name == map_name; });
    if (!view || under_map)
        return;
    constexpr float side_dp = 220, margin_dp = 12, tiles_each_way = 12;
    const float dp = screen.px_per_dp(), side = side_dp * dp, cell = side / (2 * tiles_each_way + 1);
    const Area board{static_cast<float>(window.width) - side - margin_dp * dp, margin_dp * dp, side, side};
    const Point middle{board.x + side / 2, board.y + side / 2};
    const MapPlacing placing{
        {middle.x - view->x * cell, middle.y - (static_cast<float>(AreaPlan::side) - view->z) * cell}, cell};
    Canvas &canvas = screen.canvas(verdite::ui::Layer::Back);
    draw_map_board(canvas, board);
    draw_map_plan(canvas, *view, placing, board);
    draw_map_frame(canvas, board);
}
} // namespace

std::unique_ptr<InterfaceWindow> make_map_window() { return std::make_unique<MapWindow>(); }
std::unique_ptr<InterfaceWindow> make_minimap_window() { return std::make_unique<MinimapWindow>(); }
} // namespace kf
