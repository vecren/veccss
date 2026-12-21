module veccss:html.events;
import :model;
import :html;
import rstd;

using namespace rstd::prelude;

namespace veccss::html::detail {
class ParserEvents {
    HtmlDocument &result_;
    Option<Error> &failure_;
    bool pause_scripts_;
    NodeId script_ { no_node };
    struct Observations {
        ParserObservation direct, subtree;
    };
    rstd::collections::HashMap<NodeId, Observations> observed_;
    Vec<ParserMutation> mutations_;
    Vec<ParserChange> changes_;
    Vec<MergedAttributes> merged_attributes_;
    usize old_text_bytes_ {};
    rstd::collections::HashMap<usize, Node> format_tokens_;

    auto mutation(NodeId target, bool inert, bool character_data = false) -> ParserMutation *;

  public:
    ParserEvents(HtmlDocument &result, Option<Error> &failure, bool pause_scripts)
        : result_(result), failure_(failure), pause_scripts_(pause_scripts) {}
    auto recording() const -> bool { return pause_scripts_ || !observed_.is_empty(); }
    auto pausing() const -> bool { return pause_scripts_; }
    auto paused() const -> bool { return script_ != no_node; }
    void pause(NodeId script) { script_ = script; }
    auto take_script() -> NodeId { return rstd::exchange(script_, no_node); }
    void changed(NodeId target, bool children);
    void child_change(NodeId id, bool inert, bool added, bool appended);
    void character_change(NodeId target, bool inert);
    void replace_children(NodeId target, bool inert, slice<NodeId> removed);
    void remove_children(NodeId target, bool inert);
    void merge(NodeId target, usize first);
    void remember_format(NodeId id, const Node &node);
    auto format_source(NodeId id) const -> const Node *;
    auto copy_format(NodeId id) -> NodeId;

    void observe(NodeId target, ParserObservation direct, ParserObservation subtree);
    auto take_changes() -> Vec<ParserChange>;
    auto take_mutations() -> Vec<ParserMutation>;
    auto take_merged_attributes() -> Vec<MergedAttributes>;
};
} // namespace veccss::html::detail
