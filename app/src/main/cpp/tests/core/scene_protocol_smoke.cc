#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "bridge/scene_protocol.h"

namespace {

void Check(bool condition, const char* message) {
  if (condition) return;
  std::fprintf(stderr, "FAIL: %s\n", message);
  std::exit(1);
}

}  // namespace

int main() {
  dexvm::render::SceneFrame frame;
  frame.revision = 7;
  frame.viewport_width = 720;
  frame.viewport_height = 1280;

  dexvm::render::SceneLayer layer;
  layer.layer_id = 11;
  layer.root_id = 101;
  layer.kind = dexvm::render::SceneLayerKind::kApp;
  frame.layers.push_back(layer);

  dexvm::render::SceneResource draw;
  draw.resource_id = 201;
  draw.generation = 3;
  draw.kind = dexvm::render::SceneResourceKind::kDrawStream;
  draw.bytes = {1, 2, 3, 4};
  frame.resources.push_back(draw);

  dexvm::render::SceneNode root;
  root.object_id = 101;
  root.layer_id = 11;
  root.guest_surface_id = 777;
  root.surface_external_active = true;
  root.kind = dexvm::render::SceneNodeKind::kGroup;
  root.bounds[2] = 720;
  root.bounds[3] = 1280;
  root.overscroll[1] = -36;
  root.accessibility_role =
      dexvm::render::SceneAccessibilityRole::kList;
  root.accessibility_collection_kind =
      dexvm::render::SceneCollectionKind::kGrid;
  root.accessibility_collection_selection_mode = 2;
  root.accessibility_collection_flags =
      dexvm::render::SceneAccessibilityCollectionFlags::kSceneCollectionHierarchical;
  root.accessibility_collection_rows = 3;
  root.accessibility_collection_columns = 2;
  frame.nodes.push_back(root);

  dexvm::render::SceneNode text;
  text.object_id = 102;
  text.parent_id = 101;
  text.layer_id = 11;
  text.kind = dexvm::render::SceneNodeKind::kText;
  text.bounds[2] = 300;
  text.bounds[3] = 80;
  text.text = "hello scene";
  text.text_size = 32.0f;
  text.text_color = 0xFF112233u;
  text.image_resource_id = 0;
  text.draw_resource_id = 201;
  text.accessibility_role =
      dexvm::render::SceneAccessibilityRole::kRatingBar;
  text.accessibility_range_type = dexvm::render::SceneRangeType::kFloat;
  text.accessibility_range_max = 5.0f;
  text.accessibility_range_current = 3.5f;
  text.accessibility_collection_row = 1;
  text.accessibility_collection_column = 0;
  text.accessibility_collection_row_span = 1;
  text.accessibility_collection_column_span = 2;
  frame.nodes.push_back(text);

  const std::vector<uint8_t> bytes =
      dexvm::bridge::SerializeSceneFrame(frame);
  Check(!bytes.empty(), "serialized scene must not be empty");

  dexvm::render::SceneFrame parsed;
  std::string error;
  Check(dexvm::bridge::ParseSceneFrame(
            bytes.data(), bytes.size(), &parsed, &error),
        error.c_str());
  Check(parsed.revision == 7, "revision roundtrip");
  Check(parsed.layers.size() == 1, "layer roundtrip");
  Check(parsed.nodes.size() == 2, "node roundtrip");
  Check(parsed.resources.size() == 1, "resource roundtrip");
  Check(parsed.nodes[1].text == "hello scene", "text roundtrip");
  Check(parsed.nodes[1].draw_resource_id == 201, "draw resource reference");
  Check(parsed.resources[0].bytes == draw.bytes, "resource bytes roundtrip");
  Check(parsed.nodes[0].accessibility_collection_rows == 3,
        "collection metadata roundtrip");
  Check(parsed.nodes[0].guest_surface_id == 777,
        "external surface identity roundtrip");
  Check(parsed.nodes[0].surface_external_active,
        "external surface activation roundtrip");
  Check(parsed.nodes[0].overscroll[1] == -36,
        "overscroll metadata roundtrip");
  Check(parsed.nodes[1].accessibility_role ==
            dexvm::render::SceneAccessibilityRole::kRatingBar,
        "accessibility role roundtrip");
  Check(parsed.nodes[1].accessibility_range_current == 3.5f,
        "range metadata roundtrip");

  dexvm::bridge::ViewSnapshot snapshot;
  snapshot.revision = 9;
  dexvm::bridge::ViewNode group;
  group.handle.object_id = 301;
  group.parent_id = dexvm::bridge::kNoObject;
  {
    dexvm::bridge::Prop prop;
    prop.key = dexvm::bridge::kPropIsViewGroup;
    prop.value.type = dexvm::bridge::PropType::kBool;
    prop.value.i = 1;
    group.props.push_back(prop);
  }
  snapshot.nodes.push_back(group);

  dexvm::bridge::ViewNode label;
  label.handle.object_id = 302;
  label.parent_id = 301;
  label.child_index = 0;
  label.class_name = "SeekBar";
  {
    dexvm::bridge::Prop prop;
    prop.key = dexvm::bridge::kPropBounds;
    prop.value.type = dexvm::bridge::PropType::kRect;
    prop.value.rect[2] = 200;
    prop.value.rect[3] = 60;
    label.props.push_back(prop);
  }
  {
    dexvm::bridge::Prop prop;
    prop.key = dexvm::bridge::kPropProgress;
    prop.value.type = dexvm::bridge::PropType::kInt;
    prop.value.i = 37;
    label.props.push_back(prop);
  }
  {
    dexvm::bridge::Prop prop;
    prop.key = dexvm::bridge::kPropProgressMax;
    prop.value.type = dexvm::bridge::PropType::kInt;
    prop.value.i = 80;
    label.props.push_back(prop);
  }
  {
    dexvm::bridge::Prop prop;
    prop.key = dexvm::bridge::kPropText;
    prop.value.type = dexvm::bridge::PropType::kString;
    prop.value.s = "scene";
    label.props.push_back(prop);
  }
  snapshot.nodes.push_back(label);

  dexvm::render::SceneFrame built =
      dexvm::bridge::BuildSceneFrame(snapshot, 720, 1280);
  Check(built.layers.size() == 1, "builder creates app layer");
  Check(built.nodes.size() == 2, "builder exports all nodes");
  Check(built.nodes[1].kind == dexvm::render::SceneNodeKind::kText,
        "builder infers text node");
  Check(built.nodes[1].text == "scene", "builder carries text");
  Check(built.nodes[1].accessibility_role ==
            dexvm::render::SceneAccessibilityRole::kSeekBar,
        "builder carries accessibility role");
  Check(built.nodes[1].accessibility_range_max == 80.0f &&
            built.nodes[1].accessibility_range_current == 37.0f,
        "builder carries range metadata");

  dexvm::bridge::ResetSceneFrameCache();
  const std::vector<uint8_t> full = dexvm::bridge::SubmitSceneFrame(built);
  Check(full.size() > 16 && full[6] == 1, "first submit is full scene");
  dexvm::render::SceneFrame changed = built;
  changed.revision = built.revision + 1;
  changed.nodes[1].text = "scene-patch";
  dexvm::render::SceneNode far;
  far.object_id = 303;
  far.parent_id = 301;
  far.layer_id = built.nodes[0].layer_id;
  far.child_index = 1;
  far.kind = dexvm::render::SceneNodeKind::kDraw;
  far.bounds[0] = 600;
  far.bounds[1] = 1000;
  far.bounds[2] = 650;
  far.bounds[3] = 1050;
  changed.nodes.push_back(far);
  const std::vector<uint8_t> patchBytes =
      dexvm::bridge::SubmitSceneFrame(changed);
  Check(patchBytes.size() > 16 && patchBytes[6] == 2,
        "second submit is ScenePatch");
  dexvm::render::ScenePatch semanticPatch =
      dexvm::bridge::BuildScenePatch(built, changed);
  Check(semanticPatch.damage[2] > semanticPatch.damage[0] &&
            semanticPatch.damage[3] > semanticPatch.damage[1],
        "patch carries non-empty damage");
  Check(semanticPatch.damage_rects.size() >= 2,
        "patch preserves separated damage rectangles");
  dexvm::render::SceneFrame applied;
  Check(dexvm::bridge::ApplyScenePatch(
            built, semanticPatch, &applied, &error),
        error.c_str());
  Check(applied.nodes[1].text == "scene-patch", "patch updates node semantics");
  Check(dexvm::bridge::LastSceneRevision() == 2, "scene revision advances");

  std::puts("SCENE PROTOCOL SMOKE PASS");
  return 0;
}
