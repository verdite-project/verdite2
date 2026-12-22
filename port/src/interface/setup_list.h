#ifndef KF_INTERFACE_SETUP_LIST_H
#define KF_INTERFACE_SETUP_LIST_H

// A page of the setup as one list of rows, moved about as the settings
// window's are (verdite/menu_model.h): the welcome's cards, a page's groups and
// options or the summary's lines, then the ways on and back. It turns what is
// done to a row into the Setup's controls, and itself into the document's RML.
// From Verdite1's port/ui/setup_screen. Game thread.

#include <verdite/menu_model.h>
#include <verdite/setup.h>

#include <string>
#include <vector>

namespace kf {
class SetupList final : public verdite::MenuRows {
public:
    // The setup is borrowed. Its views borrow from its spec, so it outlives this too.
    explicit SetupList(verdite::Setup &setup) : setup_(setup) {}
    void show(const verdite::SetupPageView &view); // what the setup now shows

    // verdite::MenuRows: the list is one tab.
    int tab_count() const override { return 1; }
    int row_count(int) const override { return static_cast<int>(lines_.size()); }
    verdite::MenuRowShape shape(int tab, int row) const override;
    void choose(int tab, int row, int choice) override;
    void step(int tab, int row, int delta) override;
    void activate(int tab, int row) override;
    void listen(int, int, int) override {}
    void clear(int, int, int) override {}

    std::string steps_rml() const; // "Step 2 of 7"
    std::string heading_rml() const;
    std::string rows_rml(const verdite::MenuModel &model) const;
    std::string help_rml(int row) const; // what the row, and its choice now, mean
    std::string showing(int row) const;  // for the agent: "Display > Aspect ratio = 16:9"

private:
    enum class LineKind : unsigned char {
        heading, // a summary section's title
        answer,  // on the summary
        preset,  // a welcome card
        tier,    // "Set everything to"
        group,
        option,
        way, // Next, Back, Finish, Skip
    };
    struct Line {
        LineKind kind;
        std::string label;
        std::string value = {}; // answer: it; way: its Setup::command
        std::size_t index = 0;  // preset: into presets; group, option: into items
    };

    const Line *line_at(int row) const;
    const verdite::SetupGroupView &group(const Line &line) const;
    const verdite::SetupOptionView &option(const Line &line) const;
    std::vector<std::string> answers(const Line &line) const;
    std::string answer_now(const Line &line, const verdite::MenuRowShape &shape) const;
    std::string row_rml(int row, const verdite::MenuModel &model) const;
    std::string list_rml(const Line &line, const verdite::MenuModel &model) const;

    verdite::Setup &setup_;
    verdite::SetupPageView view_;
    std::vector<Line> lines_;
};
} // namespace kf

#endif // KF_INTERFACE_SETUP_LIST_H
