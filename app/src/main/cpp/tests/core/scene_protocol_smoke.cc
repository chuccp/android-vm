#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "bridge/scene_protocol.h"
#include "bridge/draw_image_registry.h"

namespace nestvm::bridge {
uint32_t RegisterDrawImageRaw(const uint32_t*, int32_t, int32_t) { return 0; }
DrawImagePayload LookupDrawImagePayload(uint32_t) { return {}; }
}  // namespace nestvm::bridge

namespace {

void Check(bool condition, const char* message) {
  if (condition) return;
  std::fprintf(stderr, "FAIL: %s\n", message);
  std::exit(1);
}

nestvm::bridge::Prop MakeIntProp(uint16_t key, int32_t value) {
  nestvm::bridge::Prop prop;
  prop.key = key;
  prop.value.type = nestvm::bridge::PropType::kInt;
  prop.value.i = value;
  return prop;
}

nestvm::bridge::Prop MakeStringProp(uint16_t key, std::string value) {
  nestvm::bridge::Prop prop;
  prop.key = key;
  prop.value.type = nestvm::bridge::PropType::kString;
  prop.value.s = std::move(value);
  return prop;
}

nestvm::bridge::Prop MakeRectProp(uint16_t key, int32_t left, int32_t top,
                                 int32_t right, int32_t bottom) {
  nestvm::bridge::Prop prop;
  prop.key = key;
  prop.value.type = nestvm::bridge::PropType::kRect;
  prop.value.rect[0] = left;
  prop.value.rect[1] = top;
  prop.value.rect[2] = right;
  prop.value.rect[3] = bottom;
  return prop;
}

nestvm::bridge::Prop MakePointProp(uint16_t key, int32_t x, int32_t y) {
  nestvm::bridge::Prop prop;
  prop.key = key;
  prop.value.type = nestvm::bridge::PropType::kPoint;
  prop.value.rect[0] = x;
  prop.value.rect[1] = y;
  return prop;
}

nestvm::bridge::Prop MakeBytesProp(uint16_t key, std::vector<uint8_t> value) {
  nestvm::bridge::Prop prop;
  prop.key = key;
  prop.value.type = nestvm::bridge::PropType::kBytes;
  prop.value.bytes = std::make_shared<const std::vector<uint8_t>>(std::move(value));
  return prop;
}

uint32_t PropertyU32(const nestvm::render::SceneNode& node, uint16_t key) {
  for (const auto& property : node.properties) {
    if (property.key != key || property.payload.size() < 4) continue;
    return static_cast<uint32_t>(property.payload[0]) |
           (static_cast<uint32_t>(property.payload[1]) << 8) |
           (static_cast<uint32_t>(property.payload[2]) << 16) |
           (static_cast<uint32_t>(property.payload[3]) << 24);
  }
  return 0;
}

bool ContainsBytes(const std::vector<uint8_t>& bytes, uint32_t offset,
                   size_t length) {
  return bytes.size() >= offset + length;
}

}  // namespace

int main() {
  using namespace nestvm;
  render::SceneFrame frame;
  frame.process_id = 9;
  frame.snapshot_id = 77;
  frame.frame_token = 88;
  frame.revision = 7;
  frame.viewport_width = 720;
  frame.viewport_height = 1280;

  render::SceneLayer layer;
  layer.layer_id = 11;
  layer.window_id = 11;
  layer.root_id = 101;
  layer.kind = render::SceneLayerKind::kDialog;
  layer.z_order = 2;
  layer.modal = true;
  layer.dim_color = 0xFF000000u;
  layer.dim_alpha = 0.5f;
  layer.focus_scope = 11;
  layer.outside_tap_policy = render::SceneOutsideTapPolicy::kNone;
  layer.root_card_bounds[0] = 10;
  layer.root_card_bounds[1] = 20;
  layer.root_card_bounds[2] = 300;
  layer.root_card_bounds[3] = 400;
  layer.visible = true;
  layer.transition_progress = 0.75f;
  frame.layers.push_back(layer);

  render::SceneResource draw;
  draw.process_id = 9;
  draw.resource_id = 201;
  draw.generation = 3;
  draw.content_hash = 0x1122334455667788ull;
  draw.kind = render::SceneResourceKind::kDrawStream;
  draw.dimensions[0] = 10;
  draw.dimensions[1] = 20;
  draw.density = 2.5f;
  draw.color_space = 3;
  draw.bytes = std::make_shared<const std::vector<uint8_t>>(std::initializer_list<uint8_t>{1, 2, 3, 4});
  frame.resources.push_back(draw);

  render::SceneNode root;
  root.process_id = 9;
  root.window_id = 11;
  root.object_id = 101;
  root.layer_id = 11;
  root.guest_surface_id = 777;
  root.surface_external_active = true;
  root.kind = render::SceneNodeKind::kGroup;
  root.content_kind = render::SceneContentKind::kGroup;
  root.render_path = render::SceneRenderPath::kCanvas;
  root.semantic_role = render::SceneSemanticRole::kDialogRoot;
  root.visual_traits = render::SceneVisualTraitFlags::kSceneTraitHasText;
  root.bounds[2] = 720;
  root.bounds[3] = 1280;
  root.overscroll[1] = -36;
  root.scroll_axis = render::SceneScrollAxis::kVertical;
  root.scroll_state = render::SceneScrollState::kDragging;
  root.viewport_owner = render::SceneViewportOwner::kGuestView;
  root.scroll_viewport[0] = 720;
  root.scroll_viewport[1] = 1280;
  root.scroll_content[0] = 720;
  root.scroll_content[1] = 2400;
  root.scroll_offset[1] = 120;
  root.scroll_range[1] = 1120;
  root.drawer_side = render::SceneDrawerSide::kStart;
  root.drawer_open = true;
  root.drawer_progress = 0.5f;
  root.drawer_scrim_color = 0xFF000000u;
  root.drawer_scrim_alpha = 0.6f;
  root.accessibility_role = render::SceneAccessibilityRole::kList;
  root.accessibility_collection_kind = render::SceneCollectionKind::kGrid;
  root.accessibility_collection_selection_mode = 2;
  root.accessibility_collection_flags =
      render::SceneAccessibilityCollectionFlags::kSceneCollectionHierarchical;
  root.accessibility_collection_rows = 3;
  root.accessibility_collection_columns = 2;
  render::SceneProperty root_property;
  root_property.key =
      static_cast<uint16_t>(render::ScenePropertyKey::kPlatformWidget);
  root_property.type = render::ScenePropertyType::kU32;
  root_property.payload = {5, 0, 0, 0};
  root.properties.push_back(root_property);
  frame.nodes.push_back(root);

  render::SceneNode text;
  text.process_id = 9;
  text.window_id = 11;
  text.object_id = 102;
  text.parent_id = 101;
  text.layer_id = 11;
  text.kind = render::SceneNodeKind::kText;
  text.content_kind = render::SceneContentKind::kText;
  text.render_path = render::SceneRenderPath::kCanvas;
  text.semantic_role = render::SceneSemanticRole::kTextDisplay;
  text.bounds[2] = 300;
  text.bounds[3] = 80;
  text.text = "hello scene";
  text.text_size = 32.0f;
  text.text_color = 0xFF112233u;
  text.image_resource_id = 0;
  text.draw_resource_id = 201;
  text.accessibility_role = render::SceneAccessibilityRole::kRatingBar;
  text.accessibility_range_type = render::SceneRangeType::kFloat;
  text.accessibility_range_max = 5.0f;
  text.accessibility_range_current = 3.5f;
  text.accessibility_collection_row = 1;
  text.accessibility_collection_column = 0;
  text.accessibility_collection_row_span = 1;
  text.accessibility_collection_column_span = 2;
  frame.nodes.push_back(text);

  const std::vector<uint8_t> bytes =
      bridge::SerializeSceneFrame(frame);
  Check(!bytes.empty(), "serialized scene must not be empty");
  Check(ContainsBytes(bytes, 0, 19), "envelope has v12 header");
  Check(bytes[0] == 'S' && bytes[1] == 'C' && bytes[2] == 'N' && bytes[3] == '1',
        "scene magic");
  Check(bytes[4] == bridge::kSceneProtocolVersion && bytes[5] == 0,
        "scene version 11");
  Check(bytes[6] == 1, "full frame kind");

  render::SceneFrame parsed;
  std::string error;
  Check(bridge::ParseSceneFrame(
            bytes.data(), bytes.size(), &parsed, &error),
        error.c_str());
  Check(parsed.revision == 7, "revision roundtrip");
  Check(parsed.process_id == 9 && parsed.snapshot_id == 77 &&
            parsed.frame_token == 88,
        "frame identity roundtrip");
  Check(parsed.layers.size() == 1, "layer roundtrip");
  Check(parsed.layers[0].window_id == 11, "layer window identity");
  Check(parsed.layers[0].modal, "layer modal roundtrip");
  Check(parsed.layers[0].dim_alpha == 0.5f, "layer dim alpha roundtrip");
  Check(parsed.layers[0].focus_scope == 11, "layer focus scope roundtrip");
  Check(parsed.layers[0].root_card_bounds[3] == 400,
        "layer card bounds roundtrip");
  Check(parsed.layers[0].transition_progress == 0.75f,
        "layer transition roundtrip");
  Check(parsed.nodes.size() == 2, "node roundtrip");
  Check(parsed.resources.size() == 1, "resource roundtrip");
  Check(parsed.nodes[0].process_id == 9 && parsed.nodes[0].window_id == 11 &&
            parsed.nodes[0].content_kind == render::SceneContentKind::kGroup,
        "node identity roundtrip");
  Check(parsed.resources[0].process_id == 9 &&
            parsed.resources[0].content_hash == 0x1122334455667788ull &&
            parsed.resources[0].dimensions[0] == 10 &&
            parsed.resources[0].dimensions[1] == 20 &&
            parsed.resources[0].density == 2.5f &&
            parsed.resources[0].color_space == 3,
        "resource identity roundtrip");
  Check(parsed.nodes[1].text == "hello scene", "text roundtrip");
  Check(parsed.nodes[1].draw_resource_id == 201, "draw resource reference");
  Check(parsed.resources[0].bytes != nullptr && draw.bytes != nullptr &&
            *parsed.resources[0].bytes == *draw.bytes,
        "resource bytes roundtrip");
  Check(parsed.nodes[0].accessibility_collection_rows == 3,
        "collection metadata roundtrip");
  Check(parsed.nodes[0].guest_surface_id == 777,
        "external surface identity roundtrip");
  Check(parsed.nodes[0].surface_external_active,
        "external surface activation roundtrip");
  Check(parsed.nodes[0].overscroll[1] == -36,
        "overscroll metadata roundtrip");
  Check(parsed.nodes[0].semantic_role == render::SceneSemanticRole::kDialogRoot,
        "semantic role roundtrip");
  Check(parsed.nodes[0].scroll_range[1] == 1120, "scroll range roundtrip");
  Check(parsed.nodes[0].drawer_open && parsed.nodes[0].drawer_progress == 0.5f,
        "drawer semantics roundtrip");
  Check(parsed.nodes[0].visual_traits ==
            render::SceneVisualTraitFlags::kSceneTraitHasText,
        "visual traits roundtrip");
  Check(PropertyU32(parsed.nodes[0], 1) == 5, "typed property roundtrip");
  Check(parsed.nodes[1].accessibility_role ==
            render::SceneAccessibilityRole::kRatingBar,
        "accessibility role roundtrip");
  Check(parsed.nodes[1].accessibility_range_current == 3.5f,
        "range metadata roundtrip");

  // ---- Patch round-trip ----
  render::SceneFrame changed = parsed;
  changed.revision = 8;
  changed.nodes[1].text = "scene-patch";
  render::SceneNode added;
  added.process_id = 9;
  added.window_id = 11;
  added.object_id = 103;
  added.parent_id = 101;
  added.layer_id = 11;
  added.kind = render::SceneNodeKind::kDraw;
  added.content_kind = render::SceneContentKind::kDraw;
  added.render_path = render::SceneRenderPath::kCanvas;
  added.semantic_role = render::SceneSemanticRole::kContainer;
  added.bounds[2] = 50;
  added.bounds[3] = 50;
  changed.nodes.push_back(added);
  const render::ScenePatch semantic_patch =
      bridge::BuildScenePatch(parsed, changed);
  Check(semantic_patch.damage[2] > semantic_patch.damage[0] &&
            semantic_patch.damage[3] > semantic_patch.damage[1],
        "patch carries non-empty damage");
  Check(semantic_patch.layers.empty(),
        "unchanged layer is omitted from patch");
  const std::vector<uint8_t> patch_bytes =
      bridge::SerializeScenePatch(semantic_patch);
  Check(ContainsBytes(patch_bytes, 0, 19), "patch envelope has v12 header");
  Check(patch_bytes[6] == 2, "patch frame kind");
  render::ScenePatch parsed_patch;
  Check(bridge::ParseScenePatch(
            patch_bytes.data(), patch_bytes.size(), &parsed_patch, &error),
        error.c_str());
  render::SceneFrame applied;
  Check(bridge::ApplyScenePatch(
            parsed, parsed_patch, &applied, &error),
        error.c_str());
  Check(applied.nodes[1].text == "scene-patch", "patch updates node semantics");
  Check(applied.nodes.size() == 3, "patch adds a node");
  Check(bridge::ApplyScenePatch(
            parsed, semantic_patch, &applied, &error),
        error.c_str());
  {
    render::SceneFrame layer_changed = parsed;
    layer_changed.revision = 9;
    layer_changed.layers[0].dim_alpha = 0.9f;
    render::ScenePatch layer_patch =
        bridge::BuildScenePatch(parsed, layer_changed);
    Check(layer_patch.layers.size() == 1,
          "changed layer is carried by patch");
    render::SceneFrame layer_applied;
    Check(bridge::ApplyScenePatch(parsed, layer_patch, &layer_applied, &error),
          error.c_str());
    Check(layer_applied.layers[0].dim_alpha == 0.9f,
          "patch upserts the changed layer");
    Check(layer_applied.layers.size() == parsed.layers.size(),
          "patch keeps untouched layers");
  }
  {
    render::SceneFrame removed = parsed;
    removed.revision = 10;
    removed.nodes.erase(removed.nodes.begin() + 1);
    removed.resources.erase(removed.resources.begin());
    render::ScenePatch removal_patch =
        bridge::BuildScenePatch(parsed, removed);
    Check(removal_patch.removed_object_ids.size() == 1 &&
              removal_patch.removed_object_ids[0] == 102,
          "patch records removed node ids");
    Check(removal_patch.released_resource_ids.size() == 1 &&
              removal_patch.released_resource_ids[0] == 201,
          "patch records released resource ids");
    render::SceneFrame removal_applied;
    Check(bridge::ApplyScenePatch(parsed, removal_patch, &removal_applied,
                                  &error),
          error.c_str());
    Check(removal_applied.nodes.size() == 1,
          "removal patch drops the removed node");
    Check(removal_applied.resources.empty(),
          "removal patch drops the released resource");
  }
  {
    // Damage rects must be in screen coordinates: bounds are parent-relative
    // and a scrolling ancestor's offset applies to its children.
    render::SceneFrame base = parsed;
    base.revision = 20;
    render::SceneNode scroll;
    scroll.object_id = 901;
    scroll.layer_id = base.layers.empty() ? 0 : base.layers[0].layer_id;
    scroll.kind = render::SceneNodeKind::kDraw;
    scroll.render_path = render::SceneRenderPath::kCanvas;
    scroll.semantic_role = render::SceneSemanticRole::kScrollable;
    scroll.bounds[2] = 720;
    scroll.bounds[3] = 500;
    scroll.scroll_offset[1] = 100;
    base.nodes.push_back(scroll);
    render::SceneNode child;
    child.object_id = 902;
    child.parent_id = 901;
    child.layer_id = scroll.layer_id;
    child.kind = render::SceneNodeKind::kDraw;
    child.render_path = render::SceneRenderPath::kCanvas;
    child.semantic_role = render::SceneSemanticRole::kTextDisplay;
    child.bounds[0] = 0;
    child.bounds[1] = 150;
    child.bounds[2] = 200;
    child.bounds[3] = 200;
    child.text = "before";
    base.nodes.push_back(child);

    render::SceneFrame next = base;
    next.revision = 21;
    next.nodes.back().text = "after";
    render::ScenePatch scrolled =
        bridge::BuildScenePatch(base, next);
    bool scrolled_damage_ok = false;
    for (const auto& rect : scrolled.damage_rects) {
      if (rect[0] <= 0 && rect[1] == 50 && rect[2] >= 200 &&
          rect[3] == 100) {
        scrolled_damage_ok = true;
      }
    }
    Check(scrolled_damage_ok,
          "scrolled child damage is reported in screen coordinates");
  }

  // ---- Protocol validation ----
  {
    std::vector<uint8_t> bad_version = bytes;
    bad_version[4] = 9;
    render::SceneFrame ignored;
    Check(!bridge::ParseSceneFrame(
              bad_version.data(), bad_version.size(), &ignored, &error),
          "version mismatch rejected");
  }
  {
    render::SceneFrame truncated_args;
    Check(!bridge::ParseSceneFrame(
              bytes.data(), bytes.size() - 1, &truncated_args, &error),
          "truncated payload rejected");
  }
  {
    render::SceneFrame duplicate_props = frame;
    duplicate_props.nodes[0].properties.push_back(root_property);
    std::vector<uint8_t> duplicate_bytes =
        bridge::SerializeSceneFrame(duplicate_props);
    render::SceneFrame ignored;
    Check(!bridge::ParseSceneFrame(duplicate_bytes.data(),
                                   duplicate_bytes.size(), &ignored, &error),
          "duplicate property key rejected");
  }
  {
    render::SceneFrame unknown_props = frame;
    render::SceneProperty unknown;
    unknown.key = 999;
    unknown.type = render::ScenePropertyType::kU32;
    unknown.payload = {7, 0, 0, 0};
    unknown_props.nodes[1].properties.push_back(unknown);
    std::vector<uint8_t> unknown_bytes =
        bridge::SerializeSceneFrame(unknown_props);
    render::SceneFrame parsed_unknown;
    Check(bridge::ParseSceneFrame(unknown_bytes.data(), unknown_bytes.size(),
                                  &parsed_unknown, &error),
          error.c_str());
    Check(parsed_unknown.nodes[1].properties.empty(),
          "unknown property skipped");
  }
  {
    render::SceneFrame bad_type = frame;
    render::SceneProperty property;
    property.key =
        static_cast<uint16_t>(render::ScenePropertyKey::kPlatformWidget);
    property.type = render::ScenePropertyType::kI32;
    property.payload = {1, 0, 0, 0};
    bad_type.nodes[1].properties.push_back(property);
    std::vector<uint8_t> bad_type_bytes =
        bridge::SerializeSceneFrame(bad_type);
    render::SceneFrame ignored;
    Check(!bridge::ParseSceneFrame(bad_type_bytes.data(),
                                   bad_type_bytes.size(), &ignored, &error),
          "known property type mismatch rejected");
  }
  {
    render::SceneFrame popup_token = frame;
    render::SceneProperty property;
    property.key =
        static_cast<uint16_t>(render::ScenePropertyKey::kOverlayToken);
    property.type = render::ScenePropertyType::kU32;
    property.payload = {0x34, 0x12, 0x00, 0x00};
    popup_token.nodes[0].properties.push_back(property);
    std::vector<uint8_t> popup_bytes =
        bridge::SerializeSceneFrame(popup_token);
    render::SceneFrame parsed_popup;
    Check(bridge::ParseSceneFrame(popup_bytes.data(), popup_bytes.size(),
                                  &parsed_popup, &error),
          error.c_str());
    Check(PropertyU32(parsed_popup.nodes[0],
                      static_cast<uint16_t>(
                          render::ScenePropertyKey::kOverlayToken)) == 0x1234u,
          "popup token property round-trips");
  }
  {
    render::SceneFrame bad_popup_type = frame;
    render::SceneProperty property;
    property.key =
        static_cast<uint16_t>(render::ScenePropertyKey::kOverlayToken);
    property.type = render::ScenePropertyType::kI32;
    property.payload = {1, 0, 0, 0};
    bad_popup_type.nodes[0].properties.push_back(property);
    std::vector<uint8_t> bad_popup_bytes =
        bridge::SerializeSceneFrame(bad_popup_type);
    render::SceneFrame ignored;
    Check(!bridge::ParseSceneFrame(bad_popup_bytes.data(),
                                   bad_popup_bytes.size(), &ignored, &error),
          "popup token type mismatch rejected");
  }
  {
    render::SceneFrame bad_ref = frame;
    render::SceneProperty property;
    property.key = 998;
    property.type = render::ScenePropertyType::kResourceRef;
    property.payload = {99, 99, 0, 0};
    bad_ref.nodes[1].properties.push_back(property);
    std::vector<uint8_t> bad_ref_bytes =
        bridge::SerializeSceneFrame(bad_ref);
    render::SceneFrame ignored;
    Check(!bridge::ParseSceneFrame(bad_ref_bytes.data(),
                                   bad_ref_bytes.size(), &ignored, &error),
          "missing resource reference rejected");
  }
  {
    render::SceneFrame over_limit = frame;
    for (int i = 0; i < 40; ++i) {
      render::SceneLayer extra = layer;
      extra.layer_id = 100 + i;
      over_limit.layers.push_back(extra);
    }
    std::vector<uint8_t> over_bytes =
        bridge::SerializeSceneFrame(over_limit);
    render::SceneFrame ignored;
    Check(!bridge::ParseSceneFrame(over_bytes.data(), over_bytes.size(),
                                   &ignored, &error),
          "layer limit rejected");
  }

  // ---- Exporter semantics ----
  bridge::ViewSnapshotBuilder snapshot;
  snapshot.revision = 9;
  bridge::ViewNode group;
  group.handle.object_id = 301;
  group.parent_id = bridge::kNoObject;
  group.props.push_back(MakeIntProp(bridge::kPropIsViewGroup, 1));
  snapshot.nodes.push_back(group);

  bridge::ViewNode label;
  label.handle.object_id = 302;
  label.parent_id = 301;
  label.child_index = 0;
  label.class_name = "SeekBar";
  {
    bridge::Prop prop;
    prop.key = bridge::kPropBounds;
    prop.value.type = bridge::PropType::kRect;
    prop.value.rect[2] = 200;
    prop.value.rect[3] = 60;
    label.props.push_back(prop);
  }
  label.props.push_back(MakeIntProp(bridge::kPropProgress, 37));
  label.props.push_back(MakeIntProp(bridge::kPropProgressMax, 80));
  label.props.push_back(MakeStringProp(bridge::kPropText, "scene"));
  snapshot.nodes.push_back(label);

  bridge::ViewNode caption;
  caption.handle.object_id = 303;
  caption.parent_id = 301;
  caption.child_index = 1;
  caption.class_name = "TextView";
  {
    bridge::Prop prop;
    prop.key = bridge::kPropBounds;
    prop.value.type = bridge::PropType::kRect;
    prop.value.rect[2] = 300;
    prop.value.rect[3] = 80;
    caption.props.push_back(prop);
  }
  caption.props.push_back(MakeStringProp(bridge::kPropText, "caption"));
  snapshot.nodes.push_back(caption);

  bridge::ViewNode button;
  button.handle.object_id = 304;
  button.parent_id = 301;
  button.child_index = 2;
  button.class_name = "Button";
  {
    bridge::Prop prop;
    prop.key = bridge::kPropBounds;
    prop.value.type = bridge::PropType::kRect;
    prop.value.rect[2] = 160;
    prop.value.rect[3] = 64;
    button.props.push_back(prop);
  }
  button.props.push_back(MakeStringProp(bridge::kPropText, "OK"));
  snapshot.nodes.push_back(button);

  render::SceneFrame built =
      bridge::BuildSceneFrame(snapshot.Build(), 720, 1280);
  Check(built.layers.size() == 1, "builder creates app layer");
  Check(built.nodes.size() == 4, "builder exports all nodes");
  Check(built.nodes[1].semantic_role == render::SceneSemanticRole::kRange,
        "builder assigns range role");
  Check(built.nodes[1].render_path == render::SceneRenderPath::kHostView,
        "range drives host view path");
  Check(PropertyU32(built.nodes[1], 1) == static_cast<uint32_t>(
            render::ScenePlatformWidget::kSeekBar),
        "builder attaches platform widget hint");
  Check(built.nodes[1].accessibility_role ==
            render::SceneAccessibilityRole::kSeekBar,
        "builder carries accessibility role");
  Check(built.nodes[1].accessibility_range_max == 80.0f &&
            built.nodes[1].accessibility_range_current == 37.0f,
        "builder carries range metadata");
  Check(built.nodes[2].semantic_role == render::SceneSemanticRole::kTextDisplay,
        "builder assigns text role");
  Check(built.nodes[2].render_path == render::SceneRenderPath::kCanvas,
        "plain text stays on canvas");
  Check(built.nodes[2].text == "caption", "builder carries text");
  Check(built.nodes[3].semantic_role == render::SceneSemanticRole::kActionClick,
        "builder assigns action role");
  Check(built.nodes[3].render_path == render::SceneRenderPath::kHostView,
        "buttons use host view path");
  Check(built.nodes[3].visual_traits &
            render::SceneVisualTraitFlags::kSceneTraitHasText,
        "builder fills visual traits");

  {
    bridge::ViewSnapshotBuilder subclass_snapshot;
    subclass_snapshot.revision = 10;
    bridge::ViewNode custom_seek;
    custom_seek.handle.object_id = 351;
    custom_seek.parent_id = bridge::kNoObject;
    custom_seek.class_name = "com.example.PlayerSeekBarNew";
    {
      bridge::Prop prop;
      prop.key = bridge::kPropBounds;
      prop.value.type = bridge::PropType::kRect;
      prop.value.rect[2] = 200;
      prop.value.rect[3] = 34;
      custom_seek.props.push_back(prop);
    }
    custom_seek.props.push_back(MakeIntProp(bridge::kPropIsSeekBar, 1));
    custom_seek.props.push_back(MakeIntProp(bridge::kPropProgress, 42));
    custom_seek.props.push_back(MakeIntProp(bridge::kPropProgressMax, 180000));
    subclass_snapshot.nodes.push_back(custom_seek);

    render::SceneFrame subclass_frame =
        bridge::BuildSceneFrame(subclass_snapshot.Build(), 720, 1280);
    Check(subclass_frame.nodes.size() == 1, "subclass snapshot exports node");
    Check(subclass_frame.nodes[0].semantic_role ==
              render::SceneSemanticRole::kRange,
          "seekbar subclass inherits range role");
    Check(subclass_frame.nodes[0].render_path ==
              render::SceneRenderPath::kHostView,
          "seekbar subclass uses host view path");
    Check(PropertyU32(subclass_frame.nodes[0], 1) == static_cast<uint32_t>(
              render::ScenePlatformWidget::kSeekBar),
          "seekbar subclass keeps platform widget hint");
    Check(subclass_frame.nodes[0].progress == 42 &&
              subclass_frame.nodes[0].progress_max == 180000,
          "seekbar subclass carries progress");
  }

  {
    bridge::ViewSnapshotBuilder scroll_match;
    bridge::ViewNode scroll;
    scroll.handle.object_id = 401;
    scroll.parent_id = bridge::kNoObject;
    scroll.class_name = "ScrollView";
    scroll.props.push_back(MakeIntProp(bridge::kPropIsViewGroup, 1));
    {
      bridge::Prop prop;
      prop.key = bridge::kPropBounds;
      prop.value.type = bridge::PropType::kRect;
      prop.value.rect[2] = 720;
      prop.value.rect[3] = 800;
      scroll.props.push_back(prop);
    }
    scroll_match.nodes.push_back(scroll);
    bridge::ViewNode content;
    content.handle.object_id = 402;
    content.parent_id = 401;
    content.child_index = 0;
    content.class_name = "LinearLayout";
    content.props.push_back(MakeIntProp(bridge::kPropIsViewGroup, 1));
    {
      bridge::Prop prop;
      prop.key = bridge::kPropBounds;
      prop.value.type = bridge::PropType::kRect;
      prop.value.rect[2] = 720;
      prop.value.rect[3] = 1600;
      content.props.push_back(prop);
    }
    scroll_match.nodes.push_back(content);
    render::SceneFrame scroll_frame =
        bridge::BuildSceneFrame(scroll_match.Build(), 720, 1280);
    Check(scroll_frame.nodes[0].semantic_role ==
              render::SceneSemanticRole::kScrollable,
          "builder assigns scrollable role");
    Check(scroll_frame.nodes[0].scroll_axis ==
              render::SceneScrollAxis::kVertical,
          "builder assigns scroll axis");
    Check(scroll_frame.nodes[0].scroll_range[1] == 800,
          "builder computes scroll range");
    Check(scroll_frame.nodes[0].scroll_range[0] == 0,
          "builder computes horizontal range");
  }

  {
    bridge::ViewSnapshotBuilder list_match;
    bridge::ViewNode list;
    list.handle.object_id = 421;
    list.parent_id = bridge::kNoObject;
    list.class_name = "ListView";
    list.props.push_back(MakeIntProp(bridge::kPropIsViewGroup, 1));
    {
      bridge::Prop prop;
      prop.key = bridge::kPropBounds;
      prop.value.type = bridge::PropType::kRect;
      prop.value.rect[2] = 720;
      prop.value.rect[3] = 800;
      list.props.push_back(prop);
    }
    list_match.nodes.push_back(list);
    bridge::ViewNode row;
    row.handle.object_id = 422;
    row.parent_id = 421;
    row.child_index = 0;
    row.class_name = "TextView";
    {
      bridge::Prop prop;
      prop.key = bridge::kPropBounds;
      prop.value.type = bridge::PropType::kRect;
      prop.value.rect[2] = 720;
      prop.value.rect[3] = 2400;
      row.props.push_back(prop);
    }
    list_match.nodes.push_back(row);
    render::SceneFrame list_frame =
        bridge::BuildSceneFrame(list_match.Build(), 720, 1280);
    Check(list_frame.nodes[0].semantic_role ==
              render::SceneSemanticRole::kScrollable,
          "builder treats ListView as scrollable for host viewport scrolling");
    Check(list_frame.nodes[0].scroll_axis ==
              render::SceneScrollAxis::kVertical,
          "ListView scroll axis is vertical");
    Check(list_frame.nodes[0].scroll_range[1] == 1600,
          "ListView computes scroll range from stacked rows");
  }

  {
    bridge::ViewSnapshotBuilder drawer_match;
    bridge::ViewNode drawer;
    drawer.handle.object_id = 501;
    drawer.parent_id = bridge::kNoObject;
    drawer.class_name = "DrawerLayout";
    drawer.props.push_back(MakeIntProp(bridge::kPropIsViewGroup, 1));
    drawer.props.push_back(MakeIntProp(bridge::kPropDrawerOpen, 1));
    {
      bridge::Prop prop;
      prop.key = bridge::kPropBounds;
      prop.value.type = bridge::PropType::kRect;
      prop.value.rect[2] = 720;
      prop.value.rect[3] = 1280;
      drawer.props.push_back(prop);
    }
    drawer_match.nodes.push_back(drawer);
    bridge::ViewNode panel;
    panel.handle.object_id = 502;
    panel.parent_id = 501;
    panel.child_index = 1;
    panel.class_name = "LinearLayout";
    panel.props.push_back(MakeIntProp(bridge::kPropIsViewGroup, 1));
    {
      bridge::Prop prop;
      prop.key = bridge::kPropBounds;
      prop.value.type = bridge::PropType::kRect;
      prop.value.rect[2] = 600;
      prop.value.rect[3] = 1280;
      panel.props.push_back(prop);
    }
    drawer_match.nodes.push_back(panel);
    render::SceneFrame drawer_frame =
        bridge::BuildSceneFrame(drawer_match.Build(), 720, 1280);
    Check(drawer_frame.nodes[1].semantic_role ==
              render::SceneSemanticRole::kDrawer,
          "builder assigns drawer role");
    Check(drawer_frame.nodes[1].drawer_open, "builder exports drawer open state");
    Check(drawer_frame.nodes[1].drawer_progress == 1.0f,
          "builder exports drawer progress");
    Check(drawer_frame.nodes[1].scroll_axis == render::SceneScrollAxis::kNone,
          "drawer is not a scrollable");
  }

  {
    bridge::ViewSnapshotBuilder widgets;
    bridge::ViewNode root;
    root.handle.object_id = 601;
    root.node_generation = 7;
    root.parent_id = bridge::kNoObject;
    root.class_name = "LinearLayout";
    root.props.push_back(MakeIntProp(bridge::kPropIsViewGroup, 1));
    {
      bridge::Prop prop;
      prop.key = bridge::kPropBounds;
      prop.value.type = bridge::PropType::kRect;
      prop.value.rect[2] = 720;
      prop.value.rect[3] = 1280;
      root.props.push_back(prop);
    }
    widgets.nodes.push_back(root);
    const char* classes[] = {"RadioButton", "SwitchCompat", "ToggleButton"};
    const uint32_t expected[] = {
        static_cast<uint32_t>(render::ScenePlatformWidget::kRadioButton),
        static_cast<uint32_t>(render::ScenePlatformWidget::kSwitch),
        static_cast<uint32_t>(render::ScenePlatformWidget::kToggleButton)};
    for (int i = 0; i < 3; ++i) {
      bridge::ViewNode child;
      child.handle.object_id = 602 + i;
      child.parent_id = 601;
      child.child_index = i;
      child.class_name = classes[i];
      {
        bridge::Prop prop;
        prop.key = bridge::kPropBounds;
        prop.value.type = bridge::PropType::kRect;
        prop.value.rect[2] = 200;
        prop.value.rect[3] = 64;
        child.props.push_back(prop);
      }
      widgets.nodes.push_back(child);
      // Stored for the assertion below.
      (void)expected[i];
    }
    bridge::ViewNode surface;
    surface.handle.object_id = 610;
    surface.parent_id = 601;
    surface.child_index = 3;
    surface.class_name = "TextureView";
    {
      bridge::Prop prop;
      prop.key = bridge::kPropBounds;
      prop.value.type = bridge::PropType::kRect;
      prop.value.rect[2] = 120;
      prop.value.rect[3] = 120;
      surface.props.push_back(prop);
    }
    surface.props.push_back(MakeBytesProp(bridge::kPropSurfacePixels,
                                          {1, 0, 0, 0, 1, 0, 0, 0,
                                           0, 0, 0, 0}));
    widgets.nodes.push_back(surface);
    render::SceneFrame widget_frame =
        bridge::BuildSceneFrame(widgets.Build(), 720, 1280);
    Check(widget_frame.nodes[0].node_generation == 7,
          "builder preserves bridge node generation");
    for (int i = 0; i < 3; ++i) {
      Check(widget_frame.nodes[1 + i].render_path ==
                render::SceneRenderPath::kHostView,
            "selection widgets use host view path");
      Check(PropertyU32(widget_frame.nodes[1 + i], 1) == expected[i],
            "selection widget hint keeps its platform control");
    }
    Check(widget_frame.nodes[4].semantic_role ==
              render::SceneSemanticRole::kSurface,
          "texture node keeps surface role");
    Check(widget_frame.nodes[4].render_path ==
              render::SceneRenderPath::kCanvas,
          "cpu-only surface falls back to canvas");
    Check(widget_frame.nodes[4].kind == render::SceneNodeKind::kImage &&
              widget_frame.nodes[4].image_resource_id != 0,
          "cpu-only surface exports an image resource");
  }

  {
    bridge::ViewSnapshotBuilder pickers;
    pickers.revision = 10;
    bridge::ViewNode root;
    root.handle.object_id = 701;
    root.parent_id = bridge::kNoObject;
    root.class_name = "LinearLayout";
    root.props.push_back(MakeIntProp(bridge::kPropIsViewGroup, 1));
    root.props.push_back(MakeRectProp(bridge::kPropBounds, 0, 0, 720, 1280));
    pickers.nodes.push_back(root);

    bridge::ViewNode date;
    date.handle.object_id = 702;
    date.parent_id = 701;
    date.child_index = 0;
    date.class_name = "DatePicker";
    date.props.push_back(MakeRectProp(bridge::kPropBounds, 0, 0, 720, 900));
    date.props.push_back(
        MakeRectProp(bridge::kPropDate, 2026, 10, 20, 0));
    pickers.nodes.push_back(date);

    bridge::ViewNode time;
    time.handle.object_id = 703;
    time.parent_id = 701;
    time.child_index = 1;
    time.class_name = "TimePicker";
    time.props.push_back(MakeRectProp(bridge::kPropBounds, 0, 900, 720, 1280));
    time.props.push_back(MakePointProp(bridge::kPropTime, 9, 30));
    pickers.nodes.push_back(time);

    render::SceneFrame picker_frame =
        bridge::BuildSceneFrame(pickers.Build(), 720, 1280);
    Check(picker_frame.nodes.size() == 3, "picker snapshot exports all nodes");
    Check(picker_frame.nodes[1].semantic_role ==
              render::SceneSemanticRole::kRange,
          "date picker keeps range role");
    Check(PropertyU32(picker_frame.nodes[1], 1) == static_cast<uint32_t>(
              render::ScenePlatformWidget::kDatePicker),
          "date picker keeps platform widget");
    Check(picker_frame.nodes[1].progress == 20261020,
          "date picker encodes year/month/day in control state");
    Check(picker_frame.nodes[2].semantic_role ==
              render::SceneSemanticRole::kRange,
          "time picker keeps range role");
    Check(picker_frame.nodes[2].render_path ==
              render::SceneRenderPath::kHostView,
          "time picker keeps host view path");
    Check(PropertyU32(picker_frame.nodes[2], 1) == static_cast<uint32_t>(
              render::ScenePlatformWidget::kTimePicker),
          "time picker gets its platform widget");
    Check(picker_frame.nodes[2].progress == 571,
          "time picker encodes minutes since midnight plus one");
  }

  bridge::ResetSceneFrameCache();
  const std::vector<uint8_t> full = bridge::SubmitSceneFrame(built);
  Check(full.size() > 16 && full[6] == 1, "first submit is full scene");
  render::SceneFrame submit_changed = built;
  submit_changed.revision = built.revision + 1;
  submit_changed.nodes[2].text = "scene-patch";
  render::SceneNode far;
  far.object_id = 305;
  far.parent_id = 301;
  far.layer_id = built.nodes[0].layer_id;
  far.child_index = 3;
  far.kind = render::SceneNodeKind::kDraw;
  far.render_path = render::SceneRenderPath::kCanvas;
  far.semantic_role = render::SceneSemanticRole::kContainer;
  far.bounds[0] = 600;
  far.bounds[1] = 1000;
  far.bounds[2] = 650;
  far.bounds[3] = 1050;
  submit_changed.nodes.push_back(far);
  const std::vector<uint8_t> patch_bytes2 =
      bridge::SubmitSceneFrame(submit_changed);
  Check(patch_bytes2.size() > 16 && patch_bytes2[6] == 2,
        "second submit is ScenePatch");
  Check(bridge::LastSceneRevision() == 2, "scene revision advances");

  std::puts("SCENE PROTOCOL SMOKE PASS");
  return 0;
}
