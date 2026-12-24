#include "project_ops.hpp"

#include "exceptions.hpp"

#include "libslic3r/Format/bbs_3mf.hpp"
#include "libslic3r/Format/STL.hpp"
#include "libslic3r/Model.hpp"
#include "libslic3r/TriangleMesh.hpp"
#include "libslic3r/PrintConfig.hpp"
#include "libslic3r/Preset.hpp"
#include "libslic3r/Config.hpp"
#include "libslic3r/Orient.hpp"
#include "libslic3r/Arrange.hpp"
#include "libslic3r/ModelArrange.hpp"
#include "libslic3r/Print.hpp"
#include "libslic3r/Slicing.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <locale>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <boost/filesystem.hpp>
#include <boost/algorithm/string/join.hpp>

namespace bambu_cli {

std::vector<std::string> list_plate_names(const ProjectState& state) {
    std::vector<std::string> out;
    out.reserve(state.plate_data.size());
    for (const auto* p : state.plate_data) {
        if (p) out.push_back(p->plate_name);
        else   out.push_back("");
    }
    return out;
}

OpResult add_plate(ProjectState& state, const std::string& name) {
    OpResult r;
    if (name.empty())
        throw std::invalid_argument("plate name must be non-empty");
    for (const auto* p : state.plate_data) {
        if (p && p->plate_name == name)
            throw DuplicateNameError("plate '" + name + "' already exists");
    }
    auto* plate = new Slic3r::PlateData();
    // plate_index is 0-based and equals the plate's vector position: the
    // bbs_3mf loader stores plater_id - 1 (bbs_3mf.cpp:1642) and
    // remove_plate re-compacts indices to positions. Appending therefore
    // takes index == current size.
    plate->plate_index = static_cast<int>(state.plate_data.size());
    plate->plate_name  = name;
    // objects_and_instances + obj_inst_map start empty (new plate is empty).
    // config inherits defaults at save time.
    state.plate_data.push_back(plate);
    // A new plate starts with no custom G-code: drop any orphan entry
    // left at its index in Model::plates_custom_gcodes (keyed by plate
    // index, e.g. from a file whose map outlived a removed plate).
    state.model.plates_custom_gcodes.erase(plate->plate_index);
    r.ok = true;
    return r;
}

static int find_plate_by_name(const ProjectState& state, const std::string& name) {
    for (size_t i = 0; i < state.plate_data.size(); ++i) {
        if (state.plate_data[i] && state.plate_data[i]->plate_name == name)
            return static_cast<int>(i);
    }
    return -1;
}

OpResult remove_plate(ProjectState& state, const std::string& name) {
    OpResult r;
    int idx = find_plate_by_name(state, name);
    if (idx < 0)
        throw std::out_of_range("plate '" + name + "' not found");
    Slic3r::PlateData* pd = state.plate_data[static_cast<size_t>(idx)];
    // The plate exists but is not empty: InvalidStateError (exit 7), so a
    // script can tell this apart from "plate not found" (out_of_range ->
    // exit 6) by exit code alone.
    if (!pd->objects_and_instances.empty())
        throw InvalidStateError("plate '" + name + "' is not empty (" +
                                std::to_string(pd->objects_and_instances.size()) +
                                " instance(s)); remove objects first");
    // Forget project apply's tracked pauses on this plate before freeing
    // it: a plate added later can reuse the address (AddedPause).
    auto& ap = state.added_pauses;
    ap.erase(std::remove_if(ap.begin(), ap.end(),
                            [pd](const AddedPause& a) { return a.plate == pd; }),
             ap.end());
    state.picture_views.erase(pd);   // same reason
    delete pd;
    state.plate_data.erase(state.plate_data.begin() + idx);
    // Re-assign plate_index values to ensure contiguous 0-based sequence.
    // The BBS 3MF loader requires contiguous 1-based plater_ids on reload:
    // it checks  if (plate_index_in_file > m_plater_data.size())  and rejects
    // gaps.  Since we may have removed a plate from the middle, compact now.
    for (int i = 0; i < static_cast<int>(state.plate_data.size()); ++i) {
        if (state.plate_data[static_cast<size_t>(i)])
            state.plate_data[static_cast<size_t>(i)]->plate_index = i;
    }
    // Model::plates_custom_gcodes (pauses, color changes, ...) is keyed by
    // the same 0-based plate index, so re-key it alongside: drop the
    // removed plate's entry, shift every higher key down by one, and drop
    // any key that no plate owns (the exporter writes every key and the
    // importer reads them back unchecked). The GUI's delete_plate does not
    // re-key; the CLI diverges on purpose.
    {
        const int count = static_cast<int>(state.plate_data.size());
        std::map<int, Slic3r::CustomGCode::Info> rekeyed;
        for (auto& kv : state.model.plates_custom_gcodes) {
            if (kv.first == idx) continue;
            const int k = kv.first > idx ? kv.first - 1 : kv.first;
            if (k < 0 || k >= count) continue;
            rekeyed.emplace(k, std::move(kv.second));
        }
        state.model.plates_custom_gcodes = std::move(rekeyed);
    }
    r.ok = true;
    return r;
}

OpResult rename_plate(ProjectState& state,
                      const std::string& from,
                      const std::string& to) {
    OpResult r;
    if (to.empty())
        throw std::invalid_argument("new plate name must be non-empty");
    for (const auto* p : state.plate_data) {
        if (p && p->plate_name == to)
            throw DuplicateNameError("plate '" + to + "' already exists");
    }
    int idx = find_plate_by_name(state, from);
    if (idx < 0)
        throw std::out_of_range("plate '" + from + "' not found");
    state.plate_data[static_cast<size_t>(idx)]->plate_name = to;
    r.ok = true;
    return r;
}

static std::string derive_object_name(const std::string& stl_path) {
    boost::filesystem::path p(stl_path);
    return p.stem().string();
}

// Helper: compute bed AABB for plate 1 (base bed) from project/plate config.
// Returns defaults [0..256] x [0..256] if no printable_area config found.
static void get_bed_aabb(const Slic3r::PlateData* pd,
                         const Slic3r::DynamicPrintConfig& project_config,
                         double& bed_minx, double& bed_miny,
                         double& bed_maxx, double& bed_maxy) {
    bed_minx = 0.0; bed_miny = 0.0; bed_maxx = 256.0; bed_maxy = 256.0;
    const Slic3r::ConfigOption* pa_opt = nullptr;
    if (pd && pd->config.has("printable_area"))
        pa_opt = pd->config.option("printable_area");
    if (!pa_opt && project_config.has("printable_area"))
        pa_opt = project_config.option("printable_area");
    if (auto* pts = dynamic_cast<const Slic3r::ConfigOptionPoints*>(pa_opt)) {
        if (!pts->values.empty()) {
            bed_minx = bed_maxx = pts->values.front().x();
            bed_miny = bed_maxy = pts->values.front().y();
            for (const auto& p : pts->values) {
                bed_minx = std::min(bed_minx, p.x());
                bed_miny = std::min(bed_miny, p.y());
                bed_maxx = std::max(bed_maxx, p.x());
                bed_maxy = std::max(bed_maxy, p.y());
            }
        }
    }
}

// Compute BBS plate-world origin for a 1-based plate_index in a layout of
// total_plates plates. The GUI lays plates on a sqrt-grid with stride =
// bed_dim * 1.2 (GUI_PLATE_GAP_RATIO = 0.2 in PartPlate.cpp). Column count
// MUST come from the total plate count (PartPlate.cpp:4776 calls
// compute_colum_count(m_plate_count)) -- deriving cols from
// plate_index_1based gives wrong x/y for any plate past the first row of
// a layout with > index plates (e.g. plate 3 in a 5-plate layout sits at
// col 2 row 0 with cols=ceil(sqrt(5))=3, not col 0 row 1 from cols=2).
Slic3r::Vec3d plate_world_origin(int plate_index_1based, int total_plates,
                                 double bed_width, double bed_height) {
    // BBS PartPlateList::LOGICAL_PART_PLATE_GAP = 1.0/5.0 = 0.2
    static const double LOGICAL_PART_PLATE_GAP = 0.2;
    double stride_x = bed_width  * (1.0 + LOGICAL_PART_PLATE_GAP);
    double stride_y = bed_height * (1.0 + LOGICAL_PART_PLATE_GAP);

    // cols = ceil(sqrt(total_plates)) -- mirrors PartPlate.cpp
    // compute_colum_count and OrcaSlicer src/cli/placement.cpp::
    // plate_origin_offset.
    int n = std::max(1, total_plates);
    int cols = static_cast<int>(std::ceil(std::sqrt(static_cast<double>(n))));
    if (cols < 1) cols = 1;

    int pi = plate_index_1based - 1;   // 0-based
    int plate_col = pi % cols;
    int plate_row = pi / cols;
    return Slic3r::Vec3d(
        plate_col * stride_x,
        -plate_row * stride_y,   // GUI rows stack top-down; bed Y grows upward
        0.0
    );
}

// First free loaded_id: above every one in the plates' maps and in the
// model's instances.
static size_t next_loaded_id(const ProjectState& state) {
    size_t max_id = 0;
    for (const auto* p : state.plate_data) {
        if (!p) continue;
        for (const auto& kv : p->obj_inst_map)
            max_id = std::max(max_id, static_cast<size_t>(kv.second.second));
    }
    for (const auto* mo : state.model.objects) {
        if (!mo) continue;
        for (const auto* inst : mo->instances)
            if (inst) max_id = std::max(max_id, static_cast<size_t>(inst->loaded_id));
    }
    return max_id + 1;
}

OpResult add_object_to_plate(ProjectState& state,
                             const std::string& plate_name,
                             const std::string& stl_path,
                             const std::string& object_name_override,
                             int filament_idx,
                             const ManualTransform* tf,
                             int count,
                             ObjectRef* out_ref) {
    OpResult r;
    if (!boost::filesystem::exists(stl_path))
        throw FileNotFoundError("stl not found: " + stl_path);
    int plate_idx = find_plate_by_name(state, plate_name);
    if (plate_idx < 0)
        throw std::out_of_range("plate '" + plate_name + "' not found");

    // Count clamp: 0 or negative → 1.
    const int copies = std::max(1, count);

    // 1. Load STL into a scratch Model once; we'll deep-copy the object N times.
    //    add_object(const ModelObject&) re-issues internal ObjectIDs on each copy so
    //    each ModelObject is fully independent and gets a distinct 3MF object_id on
    //    save.  The BBS 3MF format requires a distinct object_id per plate
    //    obj_inst_map entry (map key collision otherwise drops all but one entry on
    //    reload, breaking list_objects and objects_and_instances reconstruction).
    Slic3r::Model scratch_model;
    if (!Slic3r::load_stl(stl_path.c_str(), &scratch_model))
        throw std::runtime_error("load_stl returned false for: " + stl_path);
    if (scratch_model.objects.empty() || scratch_model.objects[0]->volumes.empty())
        throw std::runtime_error("stl loaded with no geometry: " + stl_path);

    // Re-centre the object on its own bounding box, as the GUI does on STL
    // import (Plater.cpp: center_around_origin(false) for non-3MF loads).
    // load_stl centres the mesh but leaves the STL bbox centre c in the
    // volume offset. Without this step that hidden offset was added on top
    // of the instance pose: an auto-placed part floated or sat off-centre
    // by c, and a manual --translate missed the off-bed check by c. After
    // it, the instance offset is the position of the part's bbox centre,
    // and rotation and scale act about that centre (instance = T*R*S).
    Slic3r::ModelObject* scratch_obj = scratch_model.objects[0];
    scratch_obj->center_around_origin(false);
    // ModelObject::translate keeps the stale raw-mesh bbox cache, and the
    // deep copies below inherit it: drop it now.
    scratch_obj->invalidate_bounding_box();

    // Part bbox in object coordinates (centred at the origin), cached BEFORE
    // the loop since every copy shares it.
    const Slic3r::BoundingBoxf3 bbox = scratch_obj->raw_mesh_bounding_box();

    // Derive object name once.
    const std::string name = object_name_override.empty()
                             ? derive_object_name(stl_path) : object_name_override;

    Slic3r::PlateData* pd = state.plate_data[plate_idx];
    const bool manual = tf && (tf->has_translate || tf->has_rotate || tf->has_scale);

    // Track rollback range.
    // loaded_id is the 3MF identify_id and MUST be globally unique within
    // the project. Earlier implementations sized this from pd->obj_inst_map.size()
    // per-plate, which collided across freshly-empty plates — list_objects
    // then returned cross-plate matches for any filter. Compute the global
    // max across all plates' obj_inst_map entries AND all ModelInstance
    // loaded_ids (post-load 3MF state) and add 1.
    const size_t base_loaded_id = next_loaded_id(state);
    const int    base_obj_idx   = static_cast<int>(state.model.objects.size());

    // Compute bed AABB and plate-world origin.
    double bed_minx, bed_miny, bed_maxx, bed_maxy;
    get_bed_aabb(pd, state.project_config, bed_minx, bed_miny, bed_maxx, bed_maxy);

    const double bed_width  = bed_maxx - bed_minx;
    const double bed_height = bed_maxy - bed_miny;
    // BBS 3MF stores plater_id as 1-based, but loaded plate_index is 0-based
    // (bbs_3mf.cpp sets plate_index = plater_id - 1 on load).
    // add_plate() sets plate_index = max_existing_index + 1, so fresh plates
    // are also consistently 0-based: plate 1 → index=0, plate 2 → index=1, etc.
    // The GUI stride formula uses a 1-based plate number. Cols must come
    // from the total plate count, not from the per-call index -- see the
    // doc comment on plate_world_origin.
    int plate_number = pd->plate_index + 1;
    int total_plates = static_cast<int>(state.plate_data.size());
    Slic3r::Vec3d plate_origin = plate_world_origin(plate_number, total_plates,
                                                    bed_width, bed_height);

    double plate_bed_minx = bed_minx + plate_origin.x();
    double plate_bed_miny = bed_miny + plate_origin.y();
    double plate_bed_maxx = bed_maxx + plate_origin.x();
    double plate_bed_maxy = bed_maxy + plate_origin.y();

    // Stacking transform (manual mode).
    static const double DEG2RAD = 0.01745329251994329577;
    Slic3r::Vec3d stack_offset = Slic3r::Vec3d::Zero();
    Slic3r::Vec3d stack_rot    = Slic3r::Vec3d::Zero();
    Slic3r::Vec3d stack_scale  = Slic3r::Vec3d(1, 1, 1);
    if (manual) {
        Slic3r::Vec3d local_offset = tf->has_translate
            ? Slic3r::Vec3d(tf->tx, tf->ty, tf->tz) : Slic3r::Vec3d::Zero();
        // plate_bed_min == 0 for plate 1, so stack_offset == local_offset on plate 1.
        stack_offset = Slic3r::Vec3d(plate_bed_minx, plate_bed_miny, 0.0) + local_offset;
        stack_rot   = tf->has_rotate
            ? Slic3r::Vec3d(tf->rx * DEG2RAD, tf->ry * DEG2RAD, tf->rz * DEG2RAD)
            : Slic3r::Vec3d::Zero();
        stack_scale = tf->has_scale
            ? Slic3r::Vec3d(tf->sx, tf->sy, tf->sz) : Slic3r::Vec3d(1, 1, 1);
    }

    // 2–5. For each copy: deep-copy the scratch object, stamp attribution, clear
    //       pre-existing instances, add 1 instance with the computed transform.
    //       Each copy gets a distinct ModelObject (and thus a distinct 3MF object_id
    //       on save), which is required for correct BBS 3MF obj_inst_map round-trip.
    for (int k = 0; k < copies; ++k) {
        // Deep-copy: re-issues ObjectIDs so this copy is fully independent.
        Slic3r::ModelObject* obj_k = state.model.add_object(*scratch_model.objects[0]);
        int obj_idx_k = static_cast<int>(state.model.objects.size()) - 1;
        obj_k->name       = name;
        obj_k->input_file = stl_path;

        // Stamp source attribution on every volume (Bug B / Bug C fix).
        for (size_t vi = 0; vi < obj_k->volumes.size(); ++vi) {
            Slic3r::ModelVolume* vol = obj_k->volumes[vi];
            if (!vol) continue;
            vol->source.input_file = stl_path;
            vol->source.object_idx = 0;
            vol->source.volume_idx = static_cast<int>(vi);
        }

        // Clear pre-existing instances (load_stl preserves the STL's instance
        // vector; leaving them causes off-by-one in count).
        obj_k->clear_instances();

        // Add the single instance for this copy.
        Slic3r::ModelInstance* inst_k = obj_k->add_instance();

        if (manual) {
            // Stacking mode: all copies at the same pose.
            inst_k->set_offset(stack_offset);
            inst_k->set_rotation(stack_rot);
            inst_k->set_scaling_factor(stack_scale);
        } else {
            // Default placement (2026-05-29): center on plate XY + drop Z.
            // Replaces the prior sqrt-grid layout. All N copies share the same
            // offset (stacked at the bed centroid). Users who want spread-out
            // copies invoke `plate arrange` afterwards.
            const double plate_center_x = 0.5 * (plate_bed_minx + plate_bed_maxx);
            const double plate_center_y = 0.5 * (plate_bed_miny + plate_bed_maxy);
            Slic3r::Vec3d offset(
                plate_center_x - bbox.center().x(),
                plate_center_y - bbox.center().y(),
                -bbox.min.z());
            inst_k->set_offset(offset);
            inst_k->set_rotation(Slic3r::Vec3d::Zero());
            inst_k->set_scaling_factor(Slic3r::Vec3d(1, 1, 1));
        }

        // Update plate bookkeeping. Each copy gets a unique loaded_id
        // (= identify_id in 3MF) so obj_inst_map → objects_and_instances
        // reconstruction works correctly after save/reload. obj_inst_map
        // uses the CLI-canonical shape: key == loaded_id (see
        // rebuild_objects_and_instances in io.cpp).
        size_t new_loaded_id = base_loaded_id + static_cast<size_t>(k);
        inst_k->loaded_id = new_loaded_id;
        pd->obj_inst_map[static_cast<int>(new_loaded_id)] =
            {0, static_cast<int>(new_loaded_id)};
        pd->objects_and_instances.push_back({obj_idx_k, 0});

        // Off-bed check (manual mode only; scale-only AABB, rotation excluded).
        // Why rotation is excluded: rotating a bbox and re-AABB-ing inflates the
        // box artificially; the GUI's own off-bed indicator uses the same
        // scale-yes-rotation-no approximation.
        if (manual) {
            double sx = tf->has_scale ? tf->sx : 1.0;
            double sy = tf->has_scale ? tf->sy : 1.0;
            double tx = stack_offset.x();
            double ty = stack_offset.y();

            // Scaled min/max (handle negative scale by swapping).
            double bx0 = std::min(bbox.min.x() * sx, bbox.max.x() * sx) + tx;
            double bx1 = std::max(bbox.min.x() * sx, bbox.max.x() * sx) + tx;
            double by0 = std::min(bbox.min.y() * sy, bbox.max.y() * sy) + ty;
            double by1 = std::max(bbox.min.y() * sy, bbox.max.y() * sy) + ty;

            const double off_margin = 0.001;
            if (bx0 < plate_bed_minx - off_margin || by0 < plate_bed_miny - off_margin ||
                bx1 > plate_bed_maxx + off_margin || by1 > plate_bed_maxy + off_margin) {
                // Roll back: delete all ModelObjects added so far in this batch.
                int cur = static_cast<int>(state.model.objects.size());
                for (int ri = cur - 1; ri >= base_obj_idx; --ri)
                    state.model.delete_object(static_cast<size_t>(ri));
                // Clean up plate data.
                int added_so_far = k + 1;
                for (int k2 = 0; k2 < added_so_far && !pd->objects_and_instances.empty(); ++k2)
                    pd->objects_and_instances.pop_back();
                for (auto it = pd->obj_inst_map.begin(); it != pd->obj_inst_map.end(); ) {
                    size_t eid = static_cast<size_t>(it->second.second);
                    if (eid >= base_loaded_id &&
                        eid < base_loaded_id + static_cast<size_t>(copies))
                        it = pd->obj_inst_map.erase(it);
                    else ++it;
                }
                std::ostringstream os;
                os << "object '" << name << "' bbox ["
                   << bx0 << "," << by0 << "..." << bx1 << "," << by1
                   << "] off-bed (plate '" << plate_name << "' AABB ["
                   << plate_bed_minx << "," << plate_bed_miny
                   << ".." << plate_bed_maxx << "," << plate_bed_maxy << "])";
                throw PlacementFailure(os.str());
            }
        }
    }

    // 6. Filament validation + assignment.
    //    -1 means "not specified" (skip). Validated as 1-based extruder slot.
    if (filament_idx != -1) {
        const Slic3r::ConfigOption* slots_opt =
            state.project_config.option("filament_settings_id");
        size_t slot_count = 0;
        if (auto* vs = dynamic_cast<const Slic3r::ConfigOptionStrings*>(slots_opt))
            slot_count = vs->values.size();
        if (filament_idx < 1 || filament_idx > static_cast<int>(slot_count)) {
            // Roll back all copies.
            int cur = static_cast<int>(state.model.objects.size());
            for (int ri = cur - 1; ri >= base_obj_idx; --ri)
                state.model.delete_object(static_cast<size_t>(ri));
            for (int k2 = 0; k2 < copies && !pd->objects_and_instances.empty(); ++k2)
                pd->objects_and_instances.pop_back();
            for (auto it = pd->obj_inst_map.begin(); it != pd->obj_inst_map.end(); ) {
                size_t eid = static_cast<size_t>(it->second.second);
                if (eid >= base_loaded_id &&
                    eid < base_loaded_id + static_cast<size_t>(copies))
                    it = pd->obj_inst_map.erase(it);
                else ++it;
            }
            throw std::invalid_argument("filament " + std::to_string(filament_idx) +
                                        " out of range [1," + std::to_string(slot_count) + "]");
        }
        // Apply extruder to every copy (per-ModelObject config).
        for (int ki = 0; ki < copies; ++ki) {
            auto* obj_ki = state.model.objects[base_obj_idx + ki];
            if (obj_ki) obj_ki->config.set("extruder", filament_idx);
        }
    }

    if (out_ref) {
        out_ref->object_idx   = base_obj_idx;   // first copy's model index
        out_ref->instance_idx = 0;
        out_ref->object_name  = name;
    }
    r.ok = true;
    return r;
}

std::vector<ListedObject> list_objects(const ProjectState& state, const std::string& only_plate) {
    std::vector<ListedObject> out;

    // obj_inst_map is in the CLI-canonical shape (normalized at load in
    // rebuild_objects_and_instances, maintained by add_object_to_plate):
    // key == loaded_id, value = (instance_id, loaded_id). The bbs_3mf
    // reader stamps inst->loaded_id = identify_id during load
    // (bbs_3mf.cpp:2402); add_object_to_plate assigns fresh unique ones.
    // Build a loaded_id -> plate map, then enumerate model instances.

    // Step 1: build loaded_id -> plate mapping for relevant plates.
    std::map<size_t, const Slic3r::PlateData*> id_to_plate;
    for (const auto* pd : state.plate_data) {
        if (!pd) continue;
        if (!only_plate.empty() && pd->plate_name != only_plate) continue;
        for (const auto& kv : pd->obj_inst_map) {
            size_t lid = static_cast<size_t>(kv.second.second);
            if (lid > 0) id_to_plate[lid] = pd;
        }
    }

    // Step 2: enumerate all model instances and match by loaded_id.
    for (int oi = 0; oi < static_cast<int>(state.model.objects.size()); ++oi) {
        const auto* obj = state.model.objects[oi];
        if (!obj) continue;
        for (int ii = 0; ii < static_cast<int>(obj->instances.size()); ++ii) {
            const auto* inst = obj->instances[ii];
            if (!inst) continue;
            auto it = id_to_plate.find(inst->loaded_id);
            if (it == id_to_plate.end()) continue;
            const auto* pd = it->second;
            ListedObject lo;
            lo.plate_name  = pd->plate_name;
            lo.object_name = obj->name;
            const Slic3r::ConfigOption* eopt = obj->config.option("extruder");
            lo.extruder = eopt ? static_cast<const Slic3r::ConfigOptionInt*>(eopt)->value : 0;
            if (obj->volumes.size() == 1 && obj->volumes.front()->is_text()) {
                const Slic3r::TextInfo& ti = obj->volumes.front()->get_text_info();
                lo.text = ListedText{ti.m_text, ti.m_font_name, ti.m_font_size};
            }
            lo.layer_heights = listed_layer_heights(*obj, state.project_config);
            out.push_back(std::move(lo));
        }
    }
    return out;
}

// ---- Layer height taper ---------------------------------------------------

// Indices of every object with that name (group-by-name). Exit 6 if none.
static std::vector<int> objects_named(const ProjectState& state, const std::string& name) {
    std::vector<int> out;
    for (int i = 0; i < static_cast<int>(state.model.objects.size()); ++i)
        if (state.model.objects[i] && state.model.objects[i]->name == name) out.push_back(i);
    if (out.empty()) throw std::out_of_range("object '" + name + "' not found");
    return out;
}

static void forget_taper(ProjectState& state, size_t object_id) {
    auto& set = state.set_tapers;
    set.erase(std::remove_if(set.begin(), set.end(),
                             [&](const SetTaper& t) { return t.facts.object_id == object_id; }),
              set.end());
}

std::vector<TaperReport> taper_objects(ProjectState& state, const std::vector<int>& object_indices,
                                       const TaperParams& p) {
    std::vector<SetTaper> made;
    for (int i : object_indices)
        made.push_back(make_taper(*state.model.objects[static_cast<size_t>(i)], state.project_config, p));

    std::vector<TaperReport> reports;
    for (size_t k = 0; k < made.size(); ++k) {
        Slic3r::ModelObject& object = *state.model.objects[static_cast<size_t>(object_indices[k])];
        const std::string who = "object '" + object.name + "': ";
        if (!object.layer_height_profile.empty())
            state.notes.push_back(who + "replaced the variable layer heights it had");
        if (!object.layer_config_ranges.empty())
            state.notes.push_back(who + "its height ranges no longer set the layer height");
        object.layer_height_profile.set(made[k].facts.heights);
        forget_taper(state, made[k].facts.object_id);
        reports.push_back(made[k].report);
        state.set_tapers.push_back(std::move(made[k]));
    }
    return reports;
}

std::vector<TaperReport> taper_added_objects(ProjectState& state, int first, const TaperParams& p) {
    check_taper_values(p);
    std::vector<int> added;
    for (int i = first; i < static_cast<int>(state.model.objects.size()); ++i) {
        const Slic3r::ModelObject& object = *state.model.objects[static_cast<size_t>(i)];
        if (!rests_on_bed(object)) {
            const double bottom = object.get_min_z();
            throw InvalidStateError(
                "object '" + object.name + "' would not rest on the bed: its lowest point would be at z " +
                format_z(bottom) + ". Add it without the slope, run plate drop-to-bed, then object set-taper; "
                "or place it at z " + format_z(object.instances.front()->get_offset(Slic3r::Z) - bottom));
        }
        added.push_back(i);
    }
    return taper_objects(state, added, p);
}

std::vector<TaperReport> set_object_taper(ProjectState& state, const std::string& name, const TaperParams& p) {
    return taper_objects(state, objects_named(state, name), p);
}

int remove_object_taper(ProjectState& state, const std::string& name) {
    int removed = 0;
    for (int i : objects_named(state, name)) {
        Slic3r::ModelObject& object = *state.model.objects[static_cast<size_t>(i)];
        if (object.layer_height_profile.empty()) continue;
        object.layer_height_profile.clear();
        forget_taper(state, object.id().id);
        ++removed;
    }
    return removed;
}

std::vector<LayerHeightFacts> snapshot_layer_heights(const ProjectState& state) {
    std::vector<LayerHeightFacts> out;
    for (const auto* object : state.model.objects)
        if (object)
            if (auto facts = layer_height_facts(*object, state.project_config); facts && facts->applies == true)
                out.push_back(std::move(*facts));
    return out;
}

std::vector<std::string> layer_height_notes(const std::vector<LayerHeightFacts>& before, const ProjectState& state) {
    std::vector<std::string> out;
    for (const LayerHeightFacts& was : before) {
        if (std::any_of(state.set_tapers.begin(), state.set_tapers.end(),
                        [&](const SetTaper& t) { return t.facts.object_id == was.object_id; }))
            continue;
        for (const auto* object : state.model.objects) {
            if (!object || object->id().id != was.object_id) continue;
            const auto now = layer_height_facts(*object, state.project_config);
            if (!now || now->heights != was.heights) continue;
            if (const auto conflict = layer_heights_conflict(was, *now))
                out.push_back("object '" + object->name + "': " + *conflict +
                              (now->applies ? "; run object set-taper again" : ""));   // it would refuse too
        }
    }
    return out;
}

// ---- M9: object remove + object set-filament ------------------------------

OpResult remove_object(ProjectState& state, const std::string& object_name) {
    OpResult r;

    // Collect ALL indices whose name matches (group-by-name semantics from M6
    // N-objects-per-copy model).  Store in ascending order.
    std::vector<int> to_remove;
    for (int i = 0; i < static_cast<int>(state.model.objects.size()); ++i) {
        const auto* obj = state.model.objects[i];
        if (obj && obj->name == object_name)
            to_remove.push_back(i);
    }
    if (to_remove.empty())
        throw std::out_of_range("object '" + object_name + "' not found");

    // Build a lookup set for O(1) membership test (used for objects_and_instances cleanup).
    std::vector<bool> is_removed(state.model.objects.size(), false);
    for (int idx : to_remove) is_removed[static_cast<size_t>(idx)] = true;

    // Collect the loaded_id values of all instances belonging to the removed
    // objects. obj_inst_map is keyed by loaded_id (CLI-canonical shape), so
    // this set drives the cleanup below.
    std::set<size_t> removed_loaded_ids;
    for (int idx : to_remove) {
        const auto* obj = state.model.objects[idx];
        if (!obj) continue;
        for (const auto* inst : obj->instances) {
            if (inst && inst->loaded_id != 0)
                removed_loaded_ids.insert(inst->loaded_id);
        }
    }

    // Step 1: detach all instances belonging to the removed objects from every plate.
    for (auto* pd : state.plate_data) {
        if (!pd) continue;
        // objects_and_instances: keyed by (obj_idx, inst_idx) — remove by obj_idx membership.
        auto& oi = pd->objects_and_instances;
        oi.erase(std::remove_if(oi.begin(), oi.end(),
            [&](const std::pair<int,int>& p) {
                int fi = p.first;
                return fi >= 0 && fi < static_cast<int>(is_removed.size()) && is_removed[static_cast<size_t>(fi)];
            }), oi.end());
        // obj_inst_map: remove entries whose loaded_id is in the removed set.
        for (auto it = pd->obj_inst_map.begin(); it != pd->obj_inst_map.end(); ) {
            size_t lid = static_cast<size_t>(it->second.second);
            if (removed_loaded_ids.count(lid) > 0)
                it = pd->obj_inst_map.erase(it);
            else
                ++it;
        }
    }

    // Step 2: delete ModelObjects in DESCENDING index order so earlier indices
    // remain valid as we delete (each delete shifts higher-indexed objects down).
    for (int i = static_cast<int>(to_remove.size()) - 1; i >= 0; --i) {
        state.model.delete_object(static_cast<size_t>(to_remove[static_cast<size_t>(i)]));
    }

    // Step 3: renumber remaining object-index references in all plates.
    // For each remaining index ref R in a plate, count how many of the removed
    // indices were BELOW R — that is the amount by which R must be decremented.
    for (auto* pd : state.plate_data) {
        if (!pd) continue;
        auto adjust = [&](int old_idx) -> int {
            // Count how many removed indices are strictly less than old_idx.
            int decrement = 0;
            for (int rm : to_remove) {
                if (rm < old_idx) ++decrement;
            }
            return old_idx - decrement;
        };
        for (auto& p : pd->objects_and_instances)
            p.first = adjust(p.first);
        // obj_inst_map is deliberately NOT renumbered: its values are
        // (instance_id, loaded_id) — neither field is a model object
        // index. The old renumber here corrupted instance_ids by treating
        // value.first as an object index (2026-07-15 audit finding).
    }

    r.ok = true;
    return r;
}

OpResult set_object_filament(ProjectState& state,
                             const std::string& object_name,
                             int filament_idx,
                             const std::string& part_name) {
    OpResult r;

    // Collect ALL matching indices (group-by-name semantics).
    std::vector<int> matches;
    for (int i = 0; i < static_cast<int>(state.model.objects.size()); ++i) {
        const auto* obj = state.model.objects[i];
        if (obj && obj->name == object_name)
            matches.push_back(i);
    }
    if (matches.empty())
        throw std::out_of_range("object '" + object_name + "' not found");

    // Validate filament index BEFORE any mutation.
    const Slic3r::ConfigOption* slots_opt =
        state.project_config.option("filament_settings_id");
    size_t slot_count = 0;
    if (auto* vs = dynamic_cast<const Slic3r::ConfigOptionStrings*>(slots_opt))
        slot_count = vs->values.size();
    if (filament_idx < 1 || filament_idx > static_cast<int>(slot_count))
        throw std::invalid_argument("filament " + std::to_string(filament_idx) +
                                    " out of range [1," + std::to_string(slot_count) + "]");

    // Per-volume mode: collect all volumes with matching name across all
    // matched objects, then validate at least one was found.
    if (!part_name.empty()) {
        using ObjVol = std::pair<Slic3r::ModelObject*, Slic3r::ModelVolume*>;
        std::vector<ObjVol> targets;
        for (int idx : matches) {
            auto* obj = state.model.objects[idx];
            if (!obj) continue;
            for (auto* vol : obj->volumes) {
                if (vol && vol->name == part_name)
                    targets.push_back({obj, vol});
            }
        }
        if (targets.empty())
            throw std::out_of_range("part name '" + part_name + "' not found across " +
                                    std::to_string(matches.size()) + " matching object(s)");

        for (auto& [obj, vol] : targets) {
            if (vol->source.input_file.empty()) {
                vol->source.input_file = obj->input_file;
                vol->source.object_idx = 0;
                // Stamp the actual volume index within the parent object.
                for (size_t vi = 0; vi < obj->volumes.size(); ++vi) {
                    if (obj->volumes[vi] == vol) {
                        vol->source.volume_idx = static_cast<int>(vi);
                        break;
                    }
                }
            }
            vol->config.set("extruder", filament_idx);
        }
        r.ok = true;
        return r;
    }

    // Object-level mode: apply to every matching ModelObject.
    for (int idx : matches) {
        auto* obj = state.model.objects[idx];
        if (!obj) continue;

        // Bug B retrofit guard.
        for (auto* vol : obj->volumes) {
            if (vol && vol->source.input_file.empty()) {
                vol->source.input_file = obj->input_file;
                vol->source.object_idx = 0;
                vol->source.volume_idx = 0;
            }
        }
        obj->config.set("extruder", filament_idx);
    }

    r.ok = true;
    return r;
}

// ---- M7: config set / unset / list ----------------------------------------

// Helper: get filament_count from project_config.
// filament_count = length of filament_settings_id values.
// Falls back to 1 if the option is absent or empty.
static size_t get_filament_count(const Slic3r::DynamicPrintConfig& cfg) {
    const Slic3r::ConfigOption* opt = cfg.option("filament_settings_id");
    if (auto* vs = dynamic_cast<const Slic3r::ConfigOptionStrings*>(opt))
        if (!vs->values.empty())
            return vs->values.size();
    return 1;
}

// Decide which slot a config key belongs to in different_settings_to_system.
// Slot layout matches the OrcaSlicer comment block at project_ops.cpp:420-427:
//   slot 0        -> process-tab key (Preset::print_options)
//   slot 1        -> printer-tab key (Preset::printer_options)
//   slots 2..fc+1 -> per-filament dirty keys (Preset::filament_options, broadcast via -2 sentinel)
//   slot 0        -> unknown (default: process tab — GUI ignores irrelevant entries)
// Ported from OrcaSlicer/src/cli/project_ops.cpp:434-451.
static int classify_key_slot(const std::string& key) {
    using namespace Slic3r;
    {
        const auto& opts = Preset::print_options();
        if (std::find(opts.begin(), opts.end(), key) != opts.end()) return 0;
    }
    {
        const auto& opts = Preset::printer_options();
        if (std::find(opts.begin(), opts.end(), key) != opts.end()) return 1;
    }
    {
        const auto& opts = Preset::filament_options();
        if (std::find(opts.begin(), opts.end(), key) != opts.end()) return -2; // sentinel: broadcast to all filament slots
    }
    return 0;
}

// Add <key> to the named slot of different_settings_to_system. Keys are
// stored as a flat semicolon-separated string within each slot.
static void add_key_to_slot(Slic3r::ConfigOptionStrings* diff, int slot, const std::string& key) {
    std::vector<std::string> keys;
    if (!diff->values[slot].empty())
        Slic3r::unescape_strings_cstyle(diff->values[slot], keys);
    if (std::find(keys.begin(), keys.end(), key) == keys.end()) {
        keys.push_back(key);
        diff->values[slot] = boost::algorithm::join(keys, ";");
    }
}

static void remove_key_from_slot(Slic3r::ConfigOptionStrings* diff, int slot, const std::string& key) {
    std::vector<std::string> keys;
    if (!diff->values[slot].empty())
        Slic3r::unescape_strings_cstyle(diff->values[slot], keys);
    auto it = std::find(keys.begin(), keys.end(), key);
    if (it == keys.end()) return;
    keys.erase(it);
    diff->values[slot] = boost::algorithm::join(keys, ";");
}

// Mark a project-level config key as overriding the system preset. Routes
// to slot 0 (process) / slot 1 (printer) / slots 2..2+fc-1 (filament,
// broadcast across all filament slots) based on classify_key_slot.
// Replaces the prior slot-0-only add_to_different_settings_to_system.
static void add_to_different_settings_to_system(Slic3r::DynamicPrintConfig& cfg,
                                                const std::string& key) {
    size_t fc = get_filament_count(cfg);
    size_t target_size = fc + 2;

    auto* opt = cfg.option<Slic3r::ConfigOptionStrings>("different_settings_to_system",
                                                         /*create_if_missing=*/true);
    if (!opt) return;
    if (opt->values.size() < target_size)
        opt->values.resize(target_size, std::string());

    int slot = classify_key_slot(key);
    if (slot == -2) {
        // Filament key: broadcast to every filament slot (2..2+fc-1).
        for (size_t i = 0; i < fc; ++i)
            add_key_to_slot(opt, static_cast<int>(2 + i), key);
    } else {
        // Process key (slot 0), printer key (slot 1), or unknown (default 0).
        add_key_to_slot(opt, slot, key);
    }
}

// Symmetric to add_to_different_settings_to_system. Routes unset based on
// the same classifier so the unset cleans the slot the set actually wrote to.
static void remove_from_different_settings_to_system(Slic3r::DynamicPrintConfig& cfg,
                                                     const std::string& key) {
    auto* opt = cfg.option<Slic3r::ConfigOptionStrings>("different_settings_to_system",
                                                         /*create_if_missing=*/false);
    if (!opt || opt->values.empty()) return;

    size_t fc = get_filament_count(cfg);
    if (opt->values.size() < fc + 2) return;

    int slot = classify_key_slot(key);
    if (slot == -2) {
        for (size_t i = 0; i < fc; ++i)
            remove_key_from_slot(opt, static_cast<int>(2 + i), key);
    } else {
        remove_key_from_slot(opt, slot, key);
    }
}

CustomGCodeHolder first_custom_gcode_holder(const ProjectState& state,
                                            Slic3r::CustomGCode::Type type) {
    CustomGCodeHolder h;
    const bool pause = type == Slic3r::CustomGCode::PausePrint;
    for (const auto& kv : state.model.plates_custom_gcodes) {
        bool has = false;
        for (const auto& item : kv.second.gcodes)
            if (item.type == type) { has = true; break; }
        if (!has) continue;
        h.found = true;
        const int key = kv.first;
        const Slic3r::PlateData* pd =
            key >= 0 && key < static_cast<int>(state.plate_data.size())
                ? state.plate_data[static_cast<size_t>(key)] : nullptr;
        if (!pd) {
            // The exporter writes every key, so an orphan still needs the
            // config key; any plate removal drops orphan keys (remove_plate).
            // A standalone `plate add` saves (and is refused) before the
            // remove, so both steps go in one manifest.
            h.where = "custom G-code map key " + std::to_string(key) + " (no such plate)";
            h.remove_hint = "drop the orphan entry by adding and removing a scratch "
                            "plate in one `project apply <in.3mf> --manifest <m.json>` "
                            "({\"version\": 1, \"operations\": [{\"op\": \"plate.add\", "
                            "\"name\": \"tmp\"}, {\"op\": \"plate.remove\", \"name\": \"tmp\"}]})";
        } else {
            h.where = "plate " + std::to_string(key + 1);
            if (!pd->plate_name.empty()) h.where += " ('" + pd->plate_name + "')";
            if (!pause)
                h.remove_hint = "remove the template items in Bambu Studio";
            else if (pd->plate_name.empty())
                h.remove_hint = "remove the pauses in Bambu Studio (the plate has no name)";
            else
                h.remove_hint = "remove the pauses (`plate remove-pause <in.3mf> --plate \"" +
                                pd->plate_name + "\" --all`)";
        }
        return h;
    }
    return h;
}

// The project-level key a custom G-code item type needs at save time
// (the exporter reads it unguarded, see check_custom_gcode_keys in
// io.cpp), or nullptr when the type needs none.
static const char* required_key_for(Slic3r::CustomGCode::Type type) {
    switch (type) {
    case Slic3r::CustomGCode::PausePrint: return "machine_pause_gcode";
    case Slic3r::CustomGCode::Template:   return "template_custom_gcode";
    default:                              return nullptr;
    }
}

OpResult config_set(ProjectState& state,
                    const std::string& object_name,
                    const std::string& key,
                    const std::string& value) {
    OpResult r;

    // Validate the key against print_config_def.
    if (!Slic3r::print_config_def.has(key))
        throw BadConfigError("unknown config key: '" + key + "'");

    // different_settings_to_system is a system-managed key that tracks which
    // keys were user-modified. It must not be set directly by the user.
    if (key == "different_settings_to_system")
        throw BadConfigError("'different_settings_to_system' is a system-managed key "
                             "and cannot be set directly");

    Slic3r::ConfigSubstitutionContext subst_ctx{
        Slic3r::ForwardCompatibilitySubstitutionRule::Disable };

    if (object_name.empty()) {
        // A pause needs a non-empty pause G-code to do anything at slice
        // time. Refuse emptying it while the project holds a PausePrint.
        // Deserialize into a probe first so a malformed value is still
        // bad_config and project_config is untouched on refusal.
        if (key == "machine_pause_gcode") {
            const CustomGCodeHolder holder = first_custom_gcode_holder(
                state, Slic3r::CustomGCode::PausePrint);
            if (holder.found) {
                Slic3r::DynamicPrintConfig probe;
                try {
                    probe.set_deserialize(key, value, subst_ctx);
                } catch (const std::exception& ex) {
                    throw BadConfigError("invalid value for '" + key + "': " + ex.what());
                }
                if (probe.opt_string(key).empty())
                    throw InvalidStateError(
                        "cannot set '" + key + "' to empty: " + holder.where +
                        " has pause items; first " + holder.remove_hint);
            }
        }
        // Project-level: target is state.project_config (DynamicPrintConfig directly).
        try {
            state.project_config.set_deserialize(key, value, subst_ctx);
        } catch (const std::exception& ex) {
            throw BadConfigError("invalid value for '" + key + "': " + ex.what());
        }
        // Register this key in different_settings_to_system (position 0, process tab)
        // so that BambuStudio recognizes it as a user override and honors it when
        // slicing. Per-object overrides go through model_settings.config and do NOT
        // need this tracking. Filament-tab and printer-tab routing is a follow-up.
        add_to_different_settings_to_system(state.project_config, key);
    } else {
        // Group-by-name: apply the set to EVERY ModelObject whose name matches
        // (multiple matches happen when `--count N` produced N clones).
        // Sibling parity: OrcaSlicer commit c2ddf51d87 semantics.
        std::vector<int> matches;
        for (int i = 0; i < static_cast<int>(state.model.objects.size()); ++i) {
            const auto* obj = state.model.objects[i];
            if (obj && obj->name == object_name)
                matches.push_back(i);
        }
        if (matches.empty())
            throw std::out_of_range("object '" + object_name + "' not found");
        for (int idx : matches) {
            // ModelObject::config is ModelConfigObject which inherits ModelConfig.
            // ModelConfig::set_deserialize delegates to m_data.set_deserialize + touch().
            try {
                state.model.objects[idx]->config.set_deserialize(key, value, subst_ctx);
            } catch (const std::exception& ex) {
                throw BadConfigError("invalid value for '" + key + "': " + ex.what());
            }
        }
    }

    r.ok = true;
    return r;
}

OpResult config_unset(ProjectState& state,
                      const std::string& object_name,
                      const std::string& key) {
    OpResult r;

    // Validate the key against print_config_def.
    if (!Slic3r::print_config_def.has(key))
        throw BadConfigError("unknown config key: '" + key + "'");

    if (object_name.empty()) {
        if (!state.project_config.has(key))
            throw std::out_of_range("key '" + key + "' not set on target");
        // The exporter dereferences machine_pause_gcode /
        // template_custom_gcode unguarded for every PausePrint / Template
        // item; save_project would refuse the result. Refuse here instead,
        // so the failure names the step that caused it.
        for (auto type : {Slic3r::CustomGCode::PausePrint,
                          Slic3r::CustomGCode::Template}) {
            if (key != required_key_for(type)) continue;
            const CustomGCodeHolder holder = first_custom_gcode_holder(state, type);
            if (holder.found)
                throw InvalidStateError(
                    "cannot unset '" + key + "': " + holder.where + " has " +
                    (type == Slic3r::CustomGCode::PausePrint ? "pause" : "template") +
                    " items; first " + holder.remove_hint);
        }
        state.project_config.erase(key);
        // Remove from different_settings_to_system tracking so BS no longer
        // treats this key as a user override.
        remove_from_different_settings_to_system(state.project_config, key);
    } else {
        // Group-by-name: erase the key from EVERY matching ModelObject that
        // has it set. Throw unknown_reference if no match exists, or if a
        // match exists but no match has the key. Sibling parity: OrcaSlicer
        // commit c2ddf51d87 semantics.
        std::vector<int> matches;
        for (int i = 0; i < static_cast<int>(state.model.objects.size()); ++i) {
            const auto* obj = state.model.objects[i];
            if (obj && obj->name == object_name)
                matches.push_back(i);
        }
        if (matches.empty())
            throw std::out_of_range("object '" + object_name + "' not found");
        int erased = 0;
        for (int idx : matches) {
            if (state.model.objects[idx]->config.has(key)) {
                state.model.objects[idx]->config.erase(key);
                ++erased;
            }
        }
        if (erased == 0)
            throw std::out_of_range("key '" + key + "' not set on target");
    }

    r.ok = true;
    return r;
}

std::vector<ConfigEntry> config_list(const ProjectState& state,
                                     const std::string& object_name,
                                     bool only_changed) {
    std::vector<ConfigEntry> out;

    if (object_name.empty()) {
        // Project-level: single DynamicPrintConfig.
        const Slic3r::DynamicPrintConfig& cfg = state.project_config;
        std::vector<std::string> keys_to_emit;
        if (only_changed) {
            std::vector<std::string> all_keys = cfg.keys();
            if (!all_keys.empty()) {
                std::unique_ptr<Slic3r::DynamicPrintConfig> defaults(
                    Slic3r::DynamicPrintConfig::new_from_defaults_keys(all_keys));
                if (defaults) {
                    keys_to_emit = cfg.diff(*defaults);
                } else {
                    keys_to_emit = std::move(all_keys);
                }
            }
        } else {
            keys_to_emit = cfg.keys();
        }
        for (const auto& k : keys_to_emit) {
            ConfigEntry e; e.key = k; e.value = cfg.opt_serialize(k);
            out.push_back(std::move(e));
        }
        return out;
    }

    // Per-object: group-by-name.
    // Walk ALL ModelObjects whose name matches, build the UNION of their
    // explicitly-set keys (or per-match diff against defaults when
    // only_changed), and take each key's value from the first match that
    // has it. Sibling parity: OrcaSlicer commit c2ddf51d87 semantics.
    std::vector<const Slic3r::DynamicPrintConfig*> match_cfgs;
    for (int i = 0; i < static_cast<int>(state.model.objects.size()); ++i) {
        const auto* obj = state.model.objects[i];
        if (obj && obj->name == object_name)
            match_cfgs.push_back(&obj->config.get());
    }
    if (match_cfgs.empty()) return out;   // no match -> empty list

    // Build the union of keys to emit, sorted by std::set for deterministic
    // output regardless of which match contributed which key first.
    std::set<std::string> union_keys;
    for (const auto* cfg : match_cfgs) {
        std::vector<std::string> match_keys = cfg->keys();
        if (only_changed && !match_keys.empty()) {
            std::unique_ptr<Slic3r::DynamicPrintConfig> defaults(
                Slic3r::DynamicPrintConfig::new_from_defaults_keys(match_keys));
            if (defaults) {
                for (const auto& k : cfg->diff(*defaults))
                    union_keys.insert(k);
            } else {
                for (const auto& k : match_keys)
                    union_keys.insert(k);
            }
        } else {
            for (const auto& k : match_keys)
                union_keys.insert(k);
        }
    }

    // For each key, emit the value from the first match that has it.
    for (const auto& k : union_keys) {
        for (const auto* cfg : match_cfgs) {
            if (cfg->has(k)) {
                ConfigEntry e; e.key = k; e.value = cfg->opt_serialize(k);
                out.push_back(std::move(e));
                break;
            }
        }
    }
    return out;
}

// ---- D1: object split-to-parts --------------------------------------------

size_t split_object_to_parts(ProjectState& state, const std::string& name)
{
    // First-match on --name. See design note in project_ops.hpp.
    int idx = -1;
    for (int i = 0; i < static_cast<int>(state.model.objects.size()); ++i) {
        if (state.model.objects[i]->name == name) { idx = i; break; }
    }
    if (idx < 0)
        throw std::out_of_range("split-to-parts: object not found: " + name);

    Slic3r::ModelObject* obj = state.model.objects[idx];

    // Validation: exactly one volume.
    if (obj->volumes.size() != 1)
        throw InvalidStateError(
            "split-to-parts requires exactly 1 volume, got " +
            std::to_string(obj->volumes.size()));

    Slic3r::ModelVolume* vol = obj->volumes[0];

    // Validation: must be a solid model part, not a modifier/support/etc.
    if (vol->type() != Slic3r::ModelVolumeType::MODEL_PART)
        throw InvalidStateError(
            "split-to-parts: volume type must be MODEL_PART");

    if (vol->is_text())
        throw InvalidStateError("split-to-parts: '" + name +
                                "' is a text and would no longer be editable");

    // Align volume name with object name before split so resulting volumes
    // get sensible names (split() appends _1, _2, ...).
    vol->name = obj->name;

    // Capture source attribution before split — ModelVolume::split() resets
    // source on the first resulting volume (this->source = ModelVolume::Source()).
    const std::string saved_input_file = vol->source.input_file;

    // Split. filament_count is the number of loaded filament slots.
    // Scale determinant defaults to 1.f (no scaling applied during split).
    const unsigned int filament_count =
        static_cast<unsigned int>(get_filament_count(state.project_config));
    size_t parts = vol->split(filament_count);

    if (parts <= 1)
        throw InvalidStateError(
            "split-to-parts: mesh has only 1 connected component");

    // Re-stamp source.input_file on every resulting volume that lost it
    // (defense-in-depth: split() resets source on the first volume).
    if (!saved_input_file.empty()) {
        for (auto* v : obj->volumes) {
            if (v->source.input_file.empty())
                v->source.input_file = saved_input_file;
        }
    }

    return parts;
}

// ---- D2: object merge-parts -----------------------------------------------

std::string merge_object_parts(ProjectState& state,
                               const std::string& name,
                               const MergePartsParams& p)
{
    // Step a: --parts must not be empty.
    if (p.parts.empty())
        throw std::invalid_argument("merge-parts: --parts must not be empty");

    // Step b: First-match on --name.
    Slic3r::ModelObject* obj = nullptr;
    for (auto* o : state.model.objects) {
        if (o->name == name) { obj = o; break; }
    }
    if (!obj)
        throw std::out_of_range("merge-parts: object not found: " + name);

    // Step c: Lookup each part by name in obj.volumes. Track indices.
    std::vector<size_t> src_indices;
    src_indices.reserve(p.parts.size());
    for (const auto& part_name : p.parts) {
        size_t found = static_cast<size_t>(-1);
        for (size_t i = 0; i < obj->volumes.size(); ++i) {
            if (obj->volumes[i]->name == part_name) { found = i; break; }
        }
        if (found == static_cast<size_t>(-1))
            throw std::out_of_range("merge-parts: part not found: " + part_name);
        src_indices.push_back(found);
    }

    // Step d: --into must not already exist in obj.volumes.
    for (auto* v : obj->volumes) {
        if (v->name == p.into)
            throw DuplicateNameError("merge-parts: volume '" + p.into + "' already exists");
    }

    // Step e: Filament range check (if provided).
    const size_t slot_count = get_filament_count(state.project_config);
    if (p.filament != -1) {
        if (p.filament < 1 || static_cast<size_t>(p.filament) > slot_count)
            throw std::invalid_argument(
                "merge-parts: filament " + std::to_string(p.filament) +
                " out of range [1, " + std::to_string(slot_count) + "]");
    }

    // Step f: Each source must be MODEL_PART.
    for (size_t idx : src_indices) {
        if (obj->volumes[idx]->type() != Slic3r::ModelVolumeType::MODEL_PART)
            throw InvalidStateError(
                "merge-parts: part '" + obj->volumes[idx]->name + "' is not MODEL_PART");
        if (obj->volumes[idx]->is_text())
            throw InvalidStateError("merge-parts: part '" + obj->volumes[idx]->name +
                                    "' is a text and would no longer be editable");
    }

    // Step g: Each source mesh must be non-empty.
    for (size_t idx : src_indices) {
        if (obj->volumes[idx]->mesh().empty())
            throw InvalidStateError(
                "merge-parts: part '" + obj->volumes[idx]->name + "' has empty mesh");
    }

    // Step h: Filament agreement (if --filament not specified).
    int agreed_extruder = p.filament;
    if (p.filament == -1) {
        int first_ext = -1;
        for (size_t idx : src_indices) {
            int e = obj->volumes[idx]->extruder_id();
            if (first_ext == -1) { first_ext = e; }
            else if (e != first_ext)
                throw InvalidStateError(
                    "merge-parts: parts have different filament assignments; use --filament to resolve");
        }
        agreed_extruder = first_ext;
    }

    // Step i: Per-volume config: only "extruder" key allowed.
    for (size_t idx : src_indices) {
        for (const std::string& key : obj->volumes[idx]->config.keys()) {
            if (key != "extruder")
                throw InvalidStateError(
                    "merge-parts: part '" + obj->volumes[idx]->name +
                    "' has per-volume config key '" + key + "' (only extruder allowed)");
        }
    }

    // --- All validation passed -- execution ---

    // Find lowest-indexed source for placement and source attribution.
    const size_t min_src_idx =
        *std::min_element(src_indices.begin(), src_indices.end());
    const Slic3r::ModelVolume* lowest_vol = obj->volumes[min_src_idx];
    const std::string  saved_input_file  = lowest_vol->source.input_file;
    const int          saved_object_idx  = lowest_vol->source.object_idx;
    const int          saved_volume_idx  = lowest_vol->source.volume_idx;

    // Build merged TriangleMesh: bake each source's transform, then accumulate.
    Slic3r::TriangleMesh merged;
    for (size_t idx : src_indices) {
        Slic3r::TriangleMesh copy = obj->volumes[idx]->mesh();
        copy.transform(obj->volumes[idx]->get_matrix());
        merged.merge(copy);
    }

    // Capture N before adding merged volume.
    const size_t N_before = obj->volumes.size();

    // Add merged volume at end, bypassing bbox-center shift.
    Slic3r::ModelVolume* new_vol = obj->add_volume(merged, false);
    new_vol->name = p.into;
    new_vol->config.set("extruder", agreed_extruder);
    new_vol->source.input_file = saved_input_file;
    new_vol->source.object_idx = saved_object_idx;
    new_vol->source.volume_idx = saved_volume_idx;

    // Delete source volumes in reverse-index order.
    std::vector<size_t> sorted_desc(src_indices);
    std::sort(sorted_desc.begin(), sorted_desc.end(), std::greater<size_t>());
    for (size_t idx : sorted_desc) {
        obj->delete_volume(idx);
    }
    // new_vol has shifted left by S positions (all sources had idx < N_before).
    // new_vol is now at index (N_before - src_indices.size()).

    // Single-volume serialization shim.
    if (obj->volumes.size() == 1) {
        obj->config.set("extruder", agreed_extruder);
    }

    // Move merged volume to lowest-source-index slot for determinism.
    const size_t S = src_indices.size();
    const size_t current_pos = N_before - S;
    const size_t target_pos  = min_src_idx;
    if (current_pos != target_pos) {
        std::rotate(
            obj->volumes.begin() + static_cast<std::ptrdiff_t>(target_pos),
            obj->volumes.begin() + static_cast<std::ptrdiff_t>(current_pos),
            obj->volumes.begin() + static_cast<std::ptrdiff_t>(current_pos) + 1
        );
    }

    return "merge-parts: " + std::to_string(S) + " parts -> '" +
           p.into + "' in " + name + ".";
}

// ---------------------------------------------------------------------------
// Layout operations (2026-05-29)
// ---------------------------------------------------------------------------

// Shared by plate_center, plate_drop_to_bed, plate_arrange, plate_auto_orient.
// Sources the (obj_idx, instance_idx) pairs from PlateData::objects_and_instances,
// which io.cpp:55-73 rebuilds at load time from loaded_id_to_loc. The
// adjacent obj_inst_map is NOT used here — its post-load key/value
// semantics (instance_idx, loaded_id) make it the wrong source for
// (obj_idx, instance_idx) iteration.
//
// Throws std::out_of_range (exit 6) if no plate matches <plate_name>.
// Empty vector means the plate exists but has no objects.
static std::vector<std::pair<int,int>>
collect_plate_instances(const ProjectState& state,
                        const std::string& plate_name) {
    for (size_t i = 0; i < state.plate_data.size(); ++i) {
        const auto* pd = state.plate_data[i];
        if (!pd) continue;
        if (pd->plate_name != plate_name) continue;
        std::vector<std::pair<int,int>> out;
        out.reserve(pd->objects_and_instances.size());
        for (const auto& p : pd->objects_and_instances)
            out.emplace_back(p.first, p.second);
        return out;
    }
    throw std::out_of_range("plate '" + plate_name + "' not found");
}

// ---------------------------------------------------------------------------
// Plate pauses (plan 2026-12-11-plate-pause-at-layer)
// ---------------------------------------------------------------------------

namespace {

namespace CG = Slic3r::CustomGCode;

// Tolerances (plan sections 3-6).
constexpr double kOnGridTol    = 1e-4;    // --z within this of Z(N) is on-grid
constexpr double kZMatchTol    = 0.0011;  // GUI lower_bound(z - 0.0011); --z match
constexpr double kWindowEps    = 1e-9;    // tie-to-upper slack of the grid window
constexpr double kOverrideTol  = 1e-6;    // object layer_height vs project

double round_1e6(double z) { return std::round(z * 1e6) / 1e6; }

std::string fmt_z(double z) { return format_z(z); }

bool opt_bool(const Slic3r::ConfigOption* o) { return o && o->getBool(); }
int  opt_int (const Slic3r::ConfigOption* o) { return o ? o->getInt() : 0; }

// Everything the pause checks need about one plate. Built without
// throwing; the checks below decide what to refuse.
struct PauseCtx {
    int         plate_idx = -1;
    std::string plate_name;
    std::vector<std::pair<int,int>> instances;   // every plate instance

    bool by_object        = false;   // effective print_sequence == ByObject
    bool spiral           = false;   // effective spiral_mode
    bool has_pause_gcode  = false;   // machine_pause_gcode present
    bool pause_gcode_empty = true;
    bool has_printable    = false;   // any printable instance

    double h     = 0.0;   // project layer_height
    double first = 0.0;   // initial_layer_print_height, or h when <= 0
    double H     = 0.0;   // top of the printable instances, raft lift included
    double h_max = 0.0;   // largest layer height in play
    int    top   = 1;     // grid mode: last layer that exists
    // Non-grid mode: false when the top cannot be predicted (a raft in
    // multi-nozzle mode, whose raft heights depend on the slice-time layer
    // grid and automatic raft filament); the top check is then skipped.
    bool   top_known = true;

    std::string grid_blocker;   // empty -> grid mode
    bool grid() const { return grid_blocker.empty(); }

    double Z(long long n) const { return first + static_cast<double>(n - 1) * h; }
};

PauseCtx make_pause_ctx(const ProjectState& state, int plate_idx) {
    PauseCtx c;
    c.plate_idx = plate_idx;
    const Slic3r::PlateData* pd = state.plate_data[static_cast<size_t>(plate_idx)];
    c.plate_name = pd ? pd->plate_name : std::string();
    if (pd)
        for (const auto& p : pd->objects_and_instances)
            c.instances.emplace_back(p.first, p.second);
    const Slic3r::DynamicPrintConfig& pc = state.project_config;

    // Effective print_sequence / spiral_mode, as PartPlate::get_real_print_seq
    // and PartPlate::get_spiral_vase_mode read them: a plate value overrides
    // the project's (print_sequence ByDefault means "use the project's").
    int seq = pc.has("print_sequence") ? opt_int(pc.option("print_sequence"))
                                       : static_cast<int>(Slic3r::PrintSequence::ByLayer);
    if (pd && pd->config.has("print_sequence")) {
        const int plate_seq = opt_int(pd->config.option("print_sequence"));
        if (plate_seq != static_cast<int>(Slic3r::PrintSequence::ByDefault))
            seq = plate_seq;
    }
    c.by_object = (seq == static_cast<int>(Slic3r::PrintSequence::ByObject));
    if (pd && pd->config.has("spiral_mode"))
        c.spiral = opt_bool(pd->config.option("spiral_mode"));
    else
        c.spiral = opt_bool(pc.option("spiral_mode"));

    c.has_pause_gcode = pc.has("machine_pause_gcode");
    c.pause_gcode_empty = !c.has_pause_gcode || pc.opt_string("machine_pause_gcode").empty();

    // Layer grid.
    const Slic3r::ConfigOption* lh = pc.option("layer_height");
    c.h = lh ? lh->getFloat() : 0.0;
    const Slic3r::ConfigOption* flh = pc.option("initial_layer_print_height");
    c.first = flh ? flh->getFloat() : 0.0;
    if (!(c.first > 0.0)) c.first = c.h;
    // h_max is the largest layer height some object on the plate actually
    // prints with; the project height counts only for objects that use it.
    bool any_object = false;

    std::string blocker;
    auto block = [&](const std::string& why) { if (blocker.empty()) blocker = why; };
    if (!(c.h > 0.0) || !std::isfinite(c.h))
        block("project layer_height is missing or not positive");
    if (Slic3r::multi_nozzle_diameter_mode_enabled(pc))
        block("multi_nozzle_diameter_mode is on");
    if (opt_bool(pc.option("precise_z_height")))
        block("precise_z_height is on");
    if (opt_int(pc.option("raft_layers")) > 0)
        block("raft_layers > 0");

    // Objects on the plate (deduplicated) and the plate height.
    const bool multi_nozzle = Slic3r::multi_nozzle_diameter_mode_enabled(pc);
    std::set<int> seen;
    std::map<int, double> raft_lift;   // object index -> first object layer bottom
    bool   any_bbox = false;
    double H = 0.0;
    for (const auto& [oi, ii] : c.instances) {
        if (oi < 0 || oi >= static_cast<int>(state.model.objects.size())) continue;
        const Slic3r::ModelObject* obj = state.model.objects[static_cast<size_t>(oi)];
        if (!obj) continue;
        if (seen.insert(oi).second) {
            any_object = true;
            const std::string who = "object '" + obj->name + "' ";
            if (opt_bool(obj->config.option("precise_z_height")))
                block(who + "has precise_z_height on");
            const Slic3r::ConfigOption* obj_raft = obj->config.option("raft_layers");
            if (opt_int(obj_raft) > 0)
                block(who + "has raft_layers > 0");
            double base_h = c.h;
            if (const auto* o = obj->config.option("layer_height")) {
                base_h = o->getFloat();
                if (std::abs(base_h - c.h) > kOverrideTol)
                    block(who + "overrides layer_height");
            }
            if (!obj->layer_height_profile.empty()) {
                // The profile spans the whole object and replaces base_h.
                block(who + "has a variable layer height profile");
                const auto prof = obj->layer_height_profile.get();
                for (size_t k = 1; k < prof.size(); k += 2)
                    c.h_max = std::max(c.h_max, static_cast<double>(prof[k]));
            } else {
                c.h_max = std::max(c.h_max, base_h);
            }
            for (const auto& range : obj->layer_config_ranges) {
                if (const auto* o = range.second.option("layer_height")) {
                    block(who + "has a height range that sets layer_height");
                    c.h_max = std::max(c.h_max, o->getFloat());
                }
            }
            // A raft lifts every object layer by the raft's thickness plus
            // its contact gap (Slicing.cpp create_from_config:
            // object_print_z_min). Use libslic3r's own computation, as the
            // GUI's layer editor does (GLCanvas3D, PrintObject::slicing_parameters).
            const int raft = obj_raft ? opt_int(obj_raft) : opt_int(pc.option("raft_layers"));
            if (raft > 0) {
                if (multi_nozzle) {
                    c.top_known = false;
                } else {
                    try {
                        const Slic3r::SlicingParameters sp = Slic3r::PrintObject::slicing_parameters(
                            pc, *obj, static_cast<float>(obj->bounding_box().max.z()));
                        raft_lift[oi] = std::max(0.0, sp.object_print_z_min);
                    } catch (...) {
                        c.top_known = false;
                    }
                }
            }
        }
        if (ii < 0 || ii >= static_cast<int>(obj->instances.size())) continue;
        const Slic3r::ModelInstance* inst = obj->instances[static_cast<size_t>(ii)];
        if (!inst || !inst->printable || !obj->printable) continue;
        c.has_printable = true;
        const Slic3r::BoundingBoxf3 bb = obj->instance_bounding_box(static_cast<size_t>(ii), false);
        if (!bb.defined) continue;
        const auto lift_it = raft_lift.find(oi);
        const double top_z = std::max(0.0, bb.max.z()) +
                             (lift_it != raft_lift.end() ? lift_it->second : 0.0);
        H = any_bbox ? std::max(H, top_z) : top_z;
        any_bbox = true;
    }
    if (!any_object) c.h_max = std::max(0.0, c.h);
    c.H = H;
    c.grid_blocker = blocker;

    // Top layer (Slicing.cpp generate_object_layers): layer 1 always
    // exists; layer k >= 2 exists iff first + (k - 1.5) * h < H.
    if (c.grid()) {
        auto exists = [&](long long k) {
            return c.first + (static_cast<double>(k) - 1.5) * c.h < c.H;
        };
        const double est = std::floor((c.H - c.first) / c.h + 1.5);
        long long k = est < 1.0 ? 1 : (est > 1e9 ? 1000000000LL : static_cast<long long>(est));
        while (k >= 2 && !exists(k)) --k;
        while (k < 1000000000LL && exists(k + 1)) ++k;
        c.top = static_cast<int>(std::max<long long>(1, k));
    }
    return c;
}

// Exact grid layer of <z>: N with |z - Z(N)| <= 1e-4, or 0 when off the
// grid (or not in grid mode).
int on_grid_layer(const PauseCtx& c, double z) {
    if (!c.grid() || !std::isfinite(z)) return 0;
    const double n = (z - c.first) / c.h + 1.0;
    if (!(n > 0.5) || n > 1e9) return 0;
    const long long N = std::llround(n);
    if (N < 1) return 0;
    return std::abs(z - c.Z(N)) <= kOnGridTol ? static_cast<int>(N) : 0;
}

// Grid window test: is <ze> inside the slicer window of the layer whose top
// is <Zn>? Ties go to the upper layer (ToolOrdering assign_custom_gcodes).
bool in_grid_window(const PauseCtx& c, double ze, double Zn) {
    const double d = ze - Zn;
    return -c.h / 2.0 - kWindowEps <= d && d < c.h / 2.0;
}

// The grid layer whose window holds <z> (grid mode), or 0 when below layer 1.
long long window_layer(const PauseCtx& c, double z) {
    const double x = (z - c.first + c.h / 2.0 + kWindowEps) / c.h;
    if (!(x >= 0.0)) return 0;
    if (x > 1e9) return 1000000000LL;
    long long N = static_cast<long long>(std::floor(x)) + 1;
    // Settle floating error at the window edges.
    while (N > 1 && !in_grid_window(c, z, c.Z(N)) && z - c.Z(N) < 0) --N;
    while (!in_grid_window(c, z, c.Z(N)) && z - c.Z(N) >= c.h / 2.0) ++N;
    return N;
}

std::string plate_label(const PauseCtx& c) { return "plate '" + c.plate_name + "'"; }

// How the shared layer-item messages name the item type they work on
// (PausePrint or Custom; plan 2026-12-16 section 6).
struct ItemWords {
    const char* name;     // "<name> at z ...", "no <name> at ..."
    const char* a_name;   // "already has <a_name> at z", "<a_name> needs layer >= 2"
    const char* fires;    // "<fires> before layer N"
    const char* need;     // "<need> print_sequence 'by layer'"
    const char* are;      // "<are> not supported there"
};

const ItemWords& words_of(CG::Type type) {
    static const ItemWords pause{"pause", "a pause", "a pause fires", "pauses need",
                                 "pauses are"};
    static const ItemWords custom{"custom G-code", "custom G-code", "custom G-code runs",
                                  "custom G-code needs", "custom G-code is"};
    return type == CG::Custom ? custom : pause;
}

// Step 3: state guards (exit 7). Only a pause needs machine_pause_gcode.
void check_item_state(const PauseCtx& c, CG::Type type) {
    const ItemWords& w = words_of(type);
    if (c.by_object)
        throw InvalidStateError(plate_label(c) + " prints by object; " + w.need +
                                " print_sequence 'by layer'");
    if (c.spiral)
        throw InvalidStateError(plate_label(c) + " uses spiral vase mode; " + w.are +
                                " not supported there");
    if (type == CG::PausePrint) {
        if (!c.has_pause_gcode)
            throw InvalidStateError("machine_pause_gcode missing from the project config");
        if (c.pause_gcode_empty)
            throw InvalidStateError("machine_pause_gcode is empty; a pause would do nothing");
    }
    if (!c.has_printable)
        throw InvalidStateError(plate_label(c) + " has no printable instance");
}

// Non-grid mode: is <z> above the plate's top (half the largest layer height
// in use of slack)? Never true when the top cannot be predicted.
bool above_nongrid_top(const PauseCtx& c, double z) {
    return c.top_known && z > c.H + c.h_max / 2.0;
}

// Step 5: top layer (exit 7). <layer> is the grid layer (grid mode).
void check_pause_top(const PauseCtx& c, int layer, double z) {
    if (c.grid()) {
        // The slicer drops items above top_print_z + EPSILON (1e-4,
        // ToolOrdering assign_custom_gcodes).
        if (layer > c.top || z > c.Z(c.top) + kOnGridTol)
            throw InvalidStateError(
                "layer " + std::to_string(layer) + " (z " + fmt_z(z) +
                ") is above the top layer " + std::to_string(c.top) + " (z " +
                fmt_z(c.Z(c.top)) + ") of " + plate_label(c) + " (height " +
                fmt_z(c.H) + " mm)");
    } else if (above_nongrid_top(c, z)) {
        throw InvalidStateError(
            "z " + fmt_z(z) + " is above the top of " + plate_label(c) +
            " (height " + fmt_z(c.H) + " mm)");
    }
}

// "nearest layer tops" hint for an off-grid z.
std::string nearest_tops(const PauseCtx& c, double z) {
    const double n = (z - c.first) / c.h + 1.0;
    long long lo = static_cast<long long>(std::floor(n));
    if (lo < 2) lo = 2;
    if (lo > 1000000000LL) lo = 1000000000LL;
    long long hi = lo + 1;
    if (z < c.Z(lo)) hi = lo;   // below layer 2: only one candidate
    std::ostringstream s;
    s << fmt_z(c.Z(lo)) << " (layer " << lo << ")";
    if (hi != lo) s << ", " << fmt_z(c.Z(hi)) << " (layer " << hi << ")";
    return s.str();
}

bool finite_positive(double z) { return std::isfinite(z) && z > 0.0; }

// Non-grid mode: z at or below the first print layer top. The slicer applies
// such an item to layer 1 (ToolOrdering assign_custom_gcodes), i.e. a pause
// before the first layer. The first layer top is `first` in every non-grid
// case (initial_layer_print_height, or h when <= 0).
bool at_or_below_first_layer(const PauseCtx& c, double z) {
    return z <= c.first + kOnGridTol;
}

int plate_index_or_throw(const ProjectState& state, const std::string& name) {
    const int idx = find_plate_by_name(state, name);
    if (idx < 0)
        throw std::out_of_range("plate '" + name + "' not found");
    return idx;
}

PausePoint point_of(const PauseCtx& c, double z) {
    return {on_grid_layer(c, z), z, c.grid()};
}

const char* item_type_name(CG::Type t) {
    switch (t) {
    case CG::PausePrint:  return "pause";
    case CG::Custom:      return "custom";
    case CG::Template:    return "template";
    case CG::ColorChange: return "color_change";
    case CG::ToolChange:  return "tool_change";
    default:              return "unknown";
    }
}

struct LayerItemsAdded {
    std::vector<PausePoint> points;
    std::string             text;   // the item text (Custom), "" for a pause
};

// add_pauses / add_custom_gcodes (plan 2026-12-11 section 4, plan
// 2026-12-16 section 4). <src> is the Custom item's text source, resolved
// after the usage checks and before the plate lookup; nullptr for a pause.
LayerItemsAdded add_layer_items(ProjectState& state,
                                const std::string& plate_name,
                                const std::vector<int>& layers,
                                const std::vector<double>& zs,
                                CG::Type type,
                                const CustomGCodeSource* src) {
    const ItemWords& w = words_of(type);

    // 1. Usage that needs no project state.
    if (plate_name.empty())
        throw std::invalid_argument("--plate must be non-empty");
    if (layers.empty() && zs.empty())
        throw std::invalid_argument("give at least one --layer or --z");
    for (int n : layers)
        if (n < 2)
            throw std::invalid_argument(
                "layer " + std::to_string(n) + " is invalid: " + w.fires +
                " before layer N, N >= 2");
    {
        std::set<int> seen;
        for (int n : layers)
            if (!seen.insert(n).second)
                throw std::invalid_argument("layer " + std::to_string(n) +
                                            " requested twice");
    }
    for (double z : zs)
        if (!finite_positive(z))
            throw std::invalid_argument("z must be a finite number > 0");
    LayerItemsAdded result;
    if (src) result.text = resolve_custom_gcode(*src);

    // 2. Plate lookup.
    const int idx = plate_index_or_throw(state, plate_name);
    const PauseCtx c = make_pause_ctx(state, idx);

    // 1'. Usage that needs the plate's grid.
    struct Target { int layer; double z; std::string what; };
    std::vector<Target> targets;
    if (c.grid()) {
        for (int n : layers)
            targets.push_back({n, round_1e6(c.Z(n)), "layer " + std::to_string(n)});
        for (double z : zs)
            if (on_grid_layer(c, z) == 0)
                throw std::invalid_argument(
                    "z " + fmt_z(z) + " is not a layer top of " + plate_label(c) +
                    "; nearest: " + nearest_tops(c, z));
        for (double z : zs) {
            const int n = on_grid_layer(c, z);
            if (n == 1)
                throw std::invalid_argument(
                    "z " + fmt_z(z) + " is the layer-1 top; " + w.a_name +
                    " needs layer >= 2");
            targets.push_back({n, round_1e6(c.Z(n)), "z " + fmt_z(z)});
        }
    } else {
        // --layer targets have no z here; step 4 refuses them.
        for (double z : zs)
            if (at_or_below_first_layer(c, z))
                throw std::invalid_argument(
                    "z " + fmt_z(z) + " is at or below the layer-1 top (" +
                    fmt_z(c.first) + "); " + w.a_name + " needs layer >= 2");
        for (double z : zs)
            targets.push_back({0, round_1e6(z), "z " + fmt_z(z)});
    }
    // Repeat: two requested items in one conflict window.
    for (size_t i = 0; i < targets.size(); ++i)
        for (size_t j = i + 1; j < targets.size(); ++j) {
            const bool same = c.grid()
                ? targets[i].layer == targets[j].layer
                : std::abs(targets[i].z - targets[j].z) <= kZMatchTol;
            if (same)
                throw std::invalid_argument(
                    targets[i].what + " and " + targets[j].what +
                    " fall on the same layer");
        }

    // 3. State guards.
    check_item_state(c, type);

    // 4. Grid guards (--layer only).
    if (!layers.empty() && !c.grid())
        throw InvalidStateError("cannot map --layer to a height on " + plate_label(c) +
                                ": " + c.grid_blocker + "; use --z");

    // 5. Top layer.
    for (const Target& t : targets)
        check_pause_top(c, t.layer, t.z);

    // 6. Conflicts with existing items: the same type is a duplicate, any
    //    other type is refused (the slicer runs one item per layer).
    auto& map = state.model.plates_custom_gcodes;
    auto it = map.find(idx);
    if (it != map.end()) {
        for (const Target& t : targets)
            for (const CG::Item& e : it->second.gcodes) {
                const bool hit = c.grid() ? in_grid_window(c, e.print_z, t.z)
                                          : std::abs(e.print_z - t.z) <= kZMatchTol;
                if (!hit) continue;
                if (e.type == type)
                    throw DuplicateNameError(
                        plate_label(c) + " already has " + w.a_name + " at z " +
                        fmt_z(e.print_z) + " (" + t.what + ")");
                throw InvalidStateError(
                    plate_label(c) + " already has a " + item_type_name(e.type) +
                    " item at z " + fmt_z(e.print_z) + " (" + t.what +
                    "); one item per layer");
            }
    }

    // Write: all checks passed.
    if (it == map.end()) {
        CG::Info info;
        const auto* fd = dynamic_cast<const Slic3r::ConfigOptionVectorBase*>(
            state.project_config.option("filament_diameter"));
        info.mode = (fd && fd->size() == 1) ? CG::SingleExtruder : CG::MultiAsSingle;
        it = map.emplace(idx, std::move(info)).first;
    }
    auto& gcodes = it->second.gcodes;
    for (const Target& t : targets) {
        const CG::Item item{t.z, type, 1, "", result.text};
        gcodes.push_back(item);
        result.points.push_back({c.grid() ? t.layer : 0, t.z, c.grid()});
    }
    // The importer keeps file order and the slicer's "lowest Z wins" relies
    // on sorted items: sort the whole vector (stable, so equal-z items keep
    // their order), not just the insertion point, in case it came unsorted.
    std::stable_sort(gcodes.begin(), gcodes.end());
    std::sort(result.points.begin(), result.points.end(),
              [](const PausePoint& a, const PausePoint& b) { return a.z < b.z; });
    return result;
}

// remove_pauses / remove_custom_gcodes: only items of <type> match.
std::vector<PausePoint> remove_layer_items(ProjectState& state,
                                           const std::string& plate_name,
                                           const std::vector<int>& layers,
                                           const std::vector<double>& zs,
                                           bool all,
                                           CG::Type type) {
    const ItemWords& w = words_of(type);

    // Usage.
    if (plate_name.empty())
        throw std::invalid_argument("--plate must be non-empty");
    if (all && (!layers.empty() || !zs.empty()))
        throw std::invalid_argument("--all is exclusive with --layer / --z");
    if (!all && layers.empty() && zs.empty())
        throw std::invalid_argument("give --layer, --z or --all");
    for (int n : layers)
        if (n < 2)
            throw std::invalid_argument(
                "layer " + std::to_string(n) + " is invalid: N >= 2");
    for (double z : zs)
        if (!finite_positive(z))
            throw std::invalid_argument("z must be a finite number > 0");

    // Plate lookup.
    const int idx = plate_index_or_throw(state, plate_name);
    const PauseCtx c = make_pause_ctx(state, idx);

    if (!layers.empty() && !c.grid())
        throw InvalidStateError("cannot map --layer to a height on " + plate_label(c) +
                                ": " + c.grid_blocker + "; use --z");

    auto& map = state.model.plates_custom_gcodes;
    auto it = map.find(idx);
    static const std::vector<CG::Item> kNone;
    const std::vector<CG::Item>& gcodes = it != map.end() ? it->second.gcodes : kNone;

    // Mark every matching item of <type>; validate every target first.
    std::vector<bool> hit(gcodes.size(), false);
    auto mark = [&](auto&& match, const std::string& what) {
        bool any = false;
        for (size_t i = 0; i < gcodes.size(); ++i)
            if (gcodes[i].type == type && match(gcodes[i].print_z)) {
                hit[i] = true;
                any = true;
            }
        if (!any)
            throw std::out_of_range(std::string("no ") + w.name + " at " + what + " on " +
                                    plate_label(c));
    };
    if (all) {
        for (size_t i = 0; i < gcodes.size(); ++i)
            hit[i] = gcodes[i].type == type;
    } else {
        for (int n : layers) {
            const double Zn = c.Z(n);
            mark([&](double ze) { return in_grid_window(c, ze, Zn); },
                 "layer " + std::to_string(n));
        }
        for (double z : zs)
            mark([&](double ze) { return std::abs(ze - z) <= kZMatchTol; },
                 "z " + fmt_z(z));
    }

    std::vector<PausePoint> out;
    if (it == map.end()) return out;   // --all on a plate with no entry
    std::vector<CG::Item> kept;
    for (size_t i = 0; i < gcodes.size(); ++i) {
        if (hit[i]) out.push_back(point_of(c, gcodes[i].print_z));
        else        kept.push_back(gcodes[i]);
    }
    if (out.empty()) return out;       // --all with none of <type>: no-op
    if (kept.empty()) map.erase(it);
    else              it->second.gcodes = std::move(kept);
    std::sort(out.begin(), out.end(),
              [](const PausePoint& a, const PausePoint& b) { return a.z < b.z; });
    return out;
}

} // namespace

const char* layer_item_name(Slic3r::CustomGCode::Type type) {
    return words_of(type).name;
}

std::string format_z(double z) {
    double r = std::round(z * 1e6) / 1e6;
    if (!std::isfinite(r)) r = z;
    if (r == 0.0) r = 0.0;   // no "-0"
    std::ostringstream os;
    os.imbue(std::locale::classic());
    if (!std::isfinite(r)) { os << r; return os.str(); }
    os << std::fixed << std::setprecision(6) << r;
    std::string s = os.str();
    if (s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    return s;
}

std::string plate_grid_blocker(const ProjectState& state, int plate_index) {
    if (plate_index < 0 || plate_index >= static_cast<int>(state.plate_data.size()) ||
        !state.plate_data[static_cast<size_t>(plate_index)])
        throw std::out_of_range("plate index " + std::to_string(plate_index + 1) +
                                " not found");
    return make_pause_ctx(state, plate_index).grid_blocker;
}

void check_layer_item_z(const ProjectState& state, int plate_index, double z,
                        Slic3r::CustomGCode::Type type) {
    if (plate_index < 0 || plate_index >= static_cast<int>(state.plate_data.size()) ||
        !state.plate_data[static_cast<size_t>(plate_index)])
        throw std::out_of_range("plate index " + std::to_string(plate_index + 1) +
                                " not found");
    const PauseCtx c = make_pause_ctx(state, plate_index);
    check_item_state(c, type);
    const std::string what = std::string(words_of(type).name) + " at z " + fmt_z(z) +
                             " on " + plate_label(c);
    int layer = 0;
    if (c.grid()) {
        layer = on_grid_layer(c, z);
        if (layer < 2)
            throw InvalidStateError(what + " is no longer on a layer top (layer >= 2)");
    } else if (at_or_below_first_layer(c, z)) {
        throw InvalidStateError(what + " is at or below the first layer top (" +
                                fmt_z(c.first) + ")");
    }
    check_pause_top(c, layer, z);
}

void check_pause_z(const ProjectState& state, int plate_index, double z) {
    check_layer_item_z(state, plate_index, z, CG::PausePrint);
}

std::vector<PausePoint> add_pauses(ProjectState& state,
                                   const std::string& plate_name,
                                   const std::vector<int>& layers,
                                   const std::vector<double>& zs) {
    return add_layer_items(state, plate_name, layers, zs, CG::PausePrint, nullptr).points;
}

AddedCustomGCodes add_custom_gcodes(ProjectState& state,
                                    const std::string& plate_name,
                                    const std::vector<int>& layers,
                                    const std::vector<double>& zs,
                                    const CustomGCodeSource& src) {
    LayerItemsAdded r = add_layer_items(state, plate_name, layers, zs, CG::Custom, &src);
    return {std::move(r.points), std::move(r.text)};
}

std::vector<PausePoint> remove_pauses(ProjectState& state,
                                      const std::string& plate_name,
                                      const std::vector<int>& layers,
                                      const std::vector<double>& zs,
                                      bool all) {
    return remove_layer_items(state, plate_name, layers, zs, all, CG::PausePrint);
}

std::vector<PausePoint> remove_custom_gcodes(ProjectState& state,
                                             const std::string& plate_name,
                                             const std::vector<int>& layers,
                                             const std::vector<double>& zs,
                                             bool all) {
    return remove_layer_items(state, plate_name, layers, zs, all, CG::Custom);
}

std::vector<ListedPlatePauses> list_pauses(const ProjectState& state,
                                           const std::string& only_plate) {
    std::vector<int> indices;
    if (!only_plate.empty()) {
        indices.push_back(plate_index_or_throw(state, only_plate));
    } else {
        for (int i = 0; i < static_cast<int>(state.plate_data.size()); ++i)
            if (state.plate_data[static_cast<size_t>(i)]) indices.push_back(i);
    }

    std::vector<ListedPlatePauses> out;
    for (int idx : indices) {
        const PauseCtx c = make_pause_ctx(state, idx);
        ListedPlatePauses lp;
        lp.plate = c.plate_name;
        lp.index = idx + 1;
        auto it = state.model.plates_custom_gcodes.find(idx);
        if (it != state.model.plates_custom_gcodes.end()) {
            std::vector<CG::Item> items = it->second.gcodes;
            std::stable_sort(items.begin(), items.end());
            for (const CG::Item& e : items) {
                ListedPlateItem li;
                li.type = item_type_name(e.type);
                li.z    = e.print_z;
                // Any bytes a GUI-made or hand-edited item holds, made
                // printable as JSON (plan 2026-12-16 section 5).
                if (e.type == CG::Custom) li.gcode = sanitize_utf8(e.extra);
                if (e.type == CG::PausePrint) ++lp.pause_count;
                // An item the slicer applies to layer 1 fires before layer 1,
                // i.e. before anything prints; add-pause refuses such a z.
                // Grid mode: the item sits in layer 1's window (or below
                // it). Non-grid mode: at or below the first layer's top.
                if (c.grid()) {
                    const long long w = window_layer(c, e.print_z);
                    const bool first_layer = w <= 1;
                    const int on = on_grid_layer(c, e.print_z);
                    li.layer = on;
                    // The slicer drops items above top_print_z + 1e-4.
                    if (w > c.top || e.print_z > c.Z(c.top) + kOnGridTol)
                        li.status = "above_top";
                    else if (first_layer) li.status = "first_layer";
                    else if (on == 0)     li.status = "off_grid";
                    else                  li.status = "ok";
                } else {
                    const bool first_layer = at_or_below_first_layer(c, e.print_z);
                    li.status = above_nongrid_top(c, e.print_z) ? "above_top"
                              : first_layer                      ? "first_layer"
                                                                 : "layer_unknown";
                }
                lp.items.push_back(std::move(li));
            }
        }
        out.push_back(std::move(lp));
    }
    return out;
}

int project_pause_count(const ProjectState& state) {
    const int count = static_cast<int>(state.plate_data.size());
    int n = 0;
    for (const auto& kv : state.model.plates_custom_gcodes) {
        if (kv.first < 0 || kv.first >= count) continue;
        for (const auto& item : kv.second.gcodes)
            if (item.type == Slic3r::CustomGCode::PausePrint) ++n;
    }
    return n;
}

// Compute (plate_index_1based, total_plates, bed_width, bed_height) for
// the named plate, plus the bed-local centroid (cx, cy). Used by
// plate_center (and reusable for plate_arrange). Throws std::out_of_range
// if the plate isn't found, std::invalid_argument if printable_area is
// degenerate.
struct PlateBedInfo {
    int           index_1based;
    int           total_plates;
    double        bed_width;
    double        bed_height;
    double        local_cx;   // bed-local centroid X
    double        local_cy;
    Slic3r::Vec3d world_origin;
};

static PlateBedInfo plate_bed_info(const ProjectState& state,
                                   const std::string& plate_name) {
    int idx_1 = 0;
    for (size_t i = 0; i < state.plate_data.size(); ++i) {
        if (state.plate_data[i] &&
            state.plate_data[i]->plate_name == plate_name) {
            idx_1 = static_cast<int>(i) + 1;
            break;
        }
    }
    if (idx_1 == 0)
        throw std::out_of_range("plate '" + plate_name + "' not found");

    const auto* pa_opt =
        state.project_config.option<Slic3r::ConfigOptionPoints>("printable_area");
    if (!pa_opt || pa_opt->values.size() < 3)
        throw std::invalid_argument("printable_area missing or < 3 points");

    const auto& pa = pa_opt->values;
    double cx = 0, cy = 0;
    double min_x = pa.front().x(), max_x = min_x;
    double min_y = pa.front().y(), max_y = min_y;
    for (const auto& p : pa) {
        cx += p.x(); cy += p.y();
        min_x = std::min(min_x, p.x()); max_x = std::max(max_x, p.x());
        min_y = std::min(min_y, p.y()); max_y = std::max(max_y, p.y());
    }
    cx /= static_cast<double>(pa.size());
    cy /= static_cast<double>(pa.size());

    PlateBedInfo info;
    info.index_1based  = idx_1;
    info.total_plates  = static_cast<int>(state.plate_data.size());
    info.bed_width     = max_x - min_x;
    info.bed_height    = max_y - min_y;
    info.local_cx      = cx;
    info.local_cy      = cy;
    info.world_origin  = plate_world_origin(info.index_1based, info.total_plates,
                                            info.bed_width, info.bed_height);
    return info;
}

OpResult plate_set_locked(ProjectState& state, const std::string& plate_name, bool locked) {
    const int idx = find_plate_by_name(state, plate_name);
    if (idx < 0) throw std::out_of_range("plate '" + plate_name + "' not found");
    state.plate_data[static_cast<size_t>(idx)]->locked = locked;
    OpResult r; r.ok = true; return r;
}

std::vector<std::string> list_locked_plate_names(const ProjectState& state) {
    std::vector<std::string> out;
    for (const auto* pd : state.plate_data)
        if (pd && pd->locked) out.push_back(pd->plate_name);
    return out;
}

static void require_unlocked(const Slic3r::PlateData& pd, const std::string& verb) {
    if (pd.locked)
        throw InvalidStateError(verb + ": plate '" + pd.plate_name + "' is locked; unlock it with `plate unlock` first");
}

OpResult plate_center(ProjectState& state, const std::string& plate_name) {
    auto pairs = collect_plate_instances(state, plate_name);
    require_unlocked(*state.plate_data[find_plate_by_name(state, plate_name)], "center");
    if (pairs.empty()) {
        OpResult r; r.ok = true; return r;
    }
    auto info = plate_bed_info(state, plate_name);
    const double target_x = info.world_origin.x() + info.local_cx;
    const double target_y = info.world_origin.y() + info.local_cy;

    for (const auto& [oi, ii] : pairs) {
        auto* inst = state.model.objects[oi]->instances[ii];
        // World-space XY centroid of the instance's mesh AABB.
        Slic3r::BoundingBoxf3 bb =
            state.model.objects[oi]->instance_bounding_box(ii, false);
        const double cx_now = 0.5 * (bb.min.x() + bb.max.x());
        const double cy_now = 0.5 * (bb.min.y() + bb.max.y());
        const auto off = inst->get_offset();
        inst->set_offset(Slic3r::Vec3d(
            off.x() + (target_x - cx_now),
            off.y() + (target_y - cy_now),
            off.z()));
    }
    OpResult r; r.ok = true; return r;
}

// Put the lowest point of the instance's model parts on z = 0. Modifiers and
// support blockers don't count, as in ModelObject::ensure_on_bed. Clears the
// object's cached bounding box, which ModelInstance's own setters leave alone:
// the slicer height read from it later must be the new one.
static void drop_instance_to_bed(Slic3r::ModelObject& obj, size_t instance_idx) {
    auto* inst = obj.instances[instance_idx];
    const auto off = inst->get_offset();
    inst->set_offset(Slic3r::Vec3d(off.x(), off.y(), off.z() - obj.get_instance_min_z(instance_idx)));
    obj.invalidate_bounding_box();
}

OpResult plate_drop_to_bed(ProjectState& state, const std::string& plate_name) {
    auto pairs = collect_plate_instances(state, plate_name);
    if (pairs.empty()) {
        OpResult r; r.ok = true; return r;
    }
    for (const auto& [oi, ii] : pairs) {
        drop_instance_to_bed(*state.model.objects[oi], static_cast<size_t>(ii));
    }
    OpResult r; r.ok = true; return r;
}

OpResult plate_auto_orient(ProjectState& state, const std::string& plate_name) {
    auto pairs = collect_plate_instances(state, plate_name);
    require_unlocked(*state.plate_data[find_plate_by_name(state, plate_name)], "auto-orient");
    if (pairs.empty()) {
        OpResult r; r.ok = true; return r;
    }
    for (const auto& [oi, ii] : pairs) {
        auto* inst = state.model.objects[oi]->instances[ii];
        Slic3r::orientation::orient(inst);
    }
    // Implicit drop after orient — rotation typically leaves the object
    // off the bed in Z. Per spec, auto-orient always finishes with drop.
    return plate_drop_to_bed(state, plate_name);
}

OpResult object_auto_orient(ProjectState& state,
                            const std::string& object_name) {
    std::vector<int> matched_obj_idx;
    for (size_t i = 0; i < state.model.objects.size(); ++i) {
        if (state.model.objects[i] &&
            state.model.objects[i]->name == object_name)
            matched_obj_idx.push_back(static_cast<int>(i));
    }
    if (matched_obj_idx.empty())
        throw std::out_of_range("object '" + object_name + "' not found");
    for (const auto* pd : state.plate_data)
        if (pd && std::any_of(pd->objects_and_instances.begin(), pd->objects_and_instances.end(), [&](const auto& on) {
                return std::find(matched_obj_idx.begin(), matched_obj_idx.end(), on.first) != matched_obj_idx.end();
            }))
            require_unlocked(*pd, "auto-orient");

    for (int oi : matched_obj_idx) {
        auto& obj = *state.model.objects[oi];
        for (size_t ii = 0; ii < obj.instances.size(); ++ii) {
            Slic3r::orientation::orient(obj.instances[ii]);
            drop_instance_to_bed(obj, ii);
        }
    }
    OpResult r; r.ok = true; return r;
}

OpResult plate_arrange(ProjectState& state, const std::string& plate_name) {
    auto pairs = collect_plate_instances(state, plate_name);
    require_unlocked(*state.plate_data[find_plate_by_name(state, plate_name)], "arrange");
    if (pairs.empty()) {
        OpResult r; r.ok = true; return r;
    }
    const auto info = plate_bed_info(state, plate_name);   // throws on degenerate

    // Build ArrangePolygons from instances. get_instance_arrange_poly
    // emits translation in world coords (Model.cpp:4240).
    Slic3r::arrangement::ArrangePolygons items;
    items.reserve(pairs.size());
    for (const auto& [oi, ii] : pairs) {
        auto* inst = state.model.objects[oi]->instances[ii];
        Slic3r::arrangement::ArrangePolygon ap =
            Slic3r::get_instance_arrange_poly(inst, state.project_config);
        // Normalize world-coord translation to plate-local. For plate 1
        // this subtracts zero. For plate >= 2 it removes the BBS stride
        // so the arrange engine sees bed-local input (otherwise the item
        // is way outside the bed polygon at bed_idx 0).
        ap.translation -= Slic3r::Vec2crd(
            Slic3r::scaled<coord_t>(info.world_origin.x()),
            Slic3r::scaled<coord_t>(info.world_origin.y()));
        items.emplace_back(std::move(ap));
    }

    // Build excludes from bed_exclude_area (consecutive groups of 4
    // rectangular points). Stricter than GUI: malformed counts throw,
    // per spec divergence note.
    Slic3r::arrangement::ArrangePolygons excludes;
    if (const auto* exc_opt = state.project_config.option<
            Slic3r::ConfigOptionPoints>("bed_exclude_area")) {
        const auto& pts = exc_opt->values;
        if (pts.size() % 4 != 0)
            throw std::invalid_argument(
                "arrange: bed_exclude_area malformed (point count not multiple of 4)");
        for (size_t i = 0; i + 3 < pts.size(); i += 4) {
            Slic3r::arrangement::ArrangePolygon e;
            for (size_t k = 0; k < 4; ++k)
                e.poly.contour.append(Slic3r::Point(
                    Slic3r::scaled<coord_t>(pts[i + k].x()),
                    Slic3r::scaled<coord_t>(pts[i + k].y())));
            e.bed_idx       = 0;   // explicit; matches PartPlate.cpp:5815
            e.is_virt_object = true;
            excludes.emplace_back(std::move(e));
        }
    }

    // Populate ArrangeParams from project config via libslic3r helpers.
    Slic3r::arrangement::ArrangeParams params;
    Slic3r::arrangement::update_arrange_params(params, state.project_config,
                                               items);
    Slic3r::arrangement::update_selected_items_inflation(items,
        state.project_config, params);
    // Deliberate CLI divergence from GUI slice path (BambuStudio.cpp:5351):
    // headless batch composition benefits unconditionally from rotation.
    params.allow_rotations = true;

    // Bed points respecting bed_shrink_* (params just got populated).
    Slic3r::Points bedpts =
        Slic3r::arrangement::get_shrink_bedpts(state.project_config, params);
    if (bedpts.size() < 3)
        throw std::invalid_argument(
            "arrange: project has no usable printable_area");

    // Run the engine.
    Slic3r::arrangement::arrange(items, excludes, bedpts, params);

    // Overflow check BEFORE applying offsets — state rollback on throw.
    int overflow = 0;
    for (const auto& ap : items) if (ap.bed_idx != 0) ++overflow;
    if (overflow > 0)
        throw PlacementFailure("arrange: " + std::to_string(overflow) +
                               " object(s) did not fit on plate '" +
                               plate_name + "'");

    // Apply: translate bed-local result back to world via plate_origin.
    // items[k].rotation is a Z-only *delta* relative to the transform that
    // was baked into the hull (get_arrange_polygon reports rotation = 0),
    // so it must be composed, not assigned — apply_arrange_result rotates
    // about UnitZ on top of the existing rotation and sets scaled X/Y,
    // leaving the Z offset untouched (Model.cpp:4276).
    for (size_t k = 0; k < pairs.size(); ++k) {
        const auto& [oi, ii] = pairs[k];
        auto* inst = state.model.objects[oi]->instances[ii];
        inst->apply_arrange_result(
            Slic3r::Vec2d(
                items[k].translation.x() +
                    Slic3r::scaled<double>(info.world_origin.x()),
                items[k].translation.y() +
                    Slic3r::scaled<double>(info.world_origin.y())),
            items[k].rotation);
    }
    OpResult r; r.ok = true; return r;
}

// ---- Text objects ----------------------------------------------------------

static void require_range(double v, double lo, double hi, const char* what, const char* unit) {
    if (v >= lo && v <= hi) return;   // false for NaN
    std::ostringstream os;
    os << what << " " << v << " out of range [" << lo << ", " << hi << "]" << unit;
    throw std::invalid_argument(os.str());
}

AddedText add_text_object(ProjectState& state, const AddTextParams& params) {
    // 1. Check everything that needs no font.
    const int plate_idx = find_plate_by_name(state, params.plate);
    if (plate_idx < 0)
        throw std::out_of_range("plate '" + params.plate + "' not found");
    const std::string text = normalize_text(params.text);
    if (text.find_first_not_of(" \t\n") == std::string::npos)
        throw std::invalid_argument("the text is empty or blank");
    if (params.font.empty() == params.font_file.empty())
        throw std::invalid_argument("give exactly one of a font name and a font file");
    TextStyle style = params.style;
    require_range(style.thickness_mm, 0.01, 1000., "thickness", " mm");
    require_range(style.char_gap_mm, -20., 200., "char gap", " mm");   // the tool's own range
    require_range(style.line_gap_mm, -1000., 1000., "line gap", " mm");
    require_range(params.rotate_deg, -180., 180., "rotation", " degrees");
    if (params.has_at && !(std::isfinite(params.at_x) && std::isfinite(params.at_y)))
        throw std::invalid_argument("the position must be two finite numbers");
    switch (params.size_by) {
    case AddTextParams::SizeBy::Size:
        require_range(style.size_mm, TEXT_SIZE_MIN, TEXT_SIZE_MAX, "font size", " mm");
        break;
    case AddTextParams::SizeBy::CapHeight:
        require_range(params.cap_height_mm, 0.01, TEXT_SIZE_MAX, "capital height", " mm");
        break;
    case AddTextParams::SizeBy::Box:
        require_range(params.box_w_mm, 0.01, 10000., "box width", " mm");
        require_range(params.box_h_mm, 0.01, 10000., "box height", " mm");
        break;
    }
    const size_t slots = get_filament_count(state.project_config);
    if (params.filament != -1 && (params.filament < 1 || static_cast<size_t>(params.filament) > slots))
        throw std::invalid_argument("filament " + std::to_string(params.filament) + " out of range [1," +
                                    std::to_string(slots) + "]");

    // 2. Font and size.
    const LoadedFont font = params.font_file.empty() ? load_installed_font(params.font)
                                                     : load_font_file(params.font_file);
    check_glyphs(font.file, text, font.face);
    if (params.size_by == AddTextParams::SizeBy::CapHeight) {
        check_glyphs(font.file, "H", font.face);   // what the size is measured on
        style.size_mm = size_for_cap_height(font.file, font.face, style, params.cap_height_mm);
    } else if (params.size_by == AddTextParams::SizeBy::Box)
        style.size_mm = size_for_box(font.file, font.face, text, style, params.box_w_mm, params.box_h_mm);
    // Below this the tool would clamp the gap, or stack the lines upside down.
    if (style.line_gap_mm < -0.9 * text_line_height_mm(font.file, style.size_mm))
        throw std::invalid_argument("line gap " + std::to_string(style.line_gap_mm) +
                                    " mm is too negative for font size " + std::to_string(style.size_mm));

    // 3. Letters and place.
    const Slic3r::TextInfo info = make_text_info(font.file, font.face, text, style, params.rotate_deg);
    Slic3r::TriangleMesh   mesh = build_text_mesh(font.file, info);
    const Slic3r::BoundingBoxf3 letters = mesh.bounding_box();

    Slic3r::PlateData* pd = state.plate_data[static_cast<size_t>(plate_idx)];
    double min_x, min_y, max_x, max_y;
    get_bed_aabb(pd, state.project_config, min_x, min_y, max_x, max_y);
    const Slic3r::Vec3d grid = plate_world_origin(pd->plate_index + 1, static_cast<int>(state.plate_data.size()),
                                                  max_x - min_x, max_y - min_y);
    const Slic3r::Vec3d corner(grid.x() + min_x, grid.y() + min_y, 0.);   // plate-local (0, 0) in the world
    const double bed_w = max_x - min_x, bed_h = max_y - min_y;

    AddedText out;
    out.anchor = params.has_at ? Slic3r::Vec2d(params.at_x, params.at_y) : Slic3r::Vec2d(bed_w / 2., bed_h / 2.);
    const Slic3r::Geometry::Transformation place = text_instance_transformation(
        corner + Slic3r::Vec3d(out.anchor.x(), out.anchor.y(), -letters.min.z()), params.rotate_deg, params.mirror);
    const Slic3r::BoundingBoxf3 world = mesh.transformed_bounding_box(place.get_matrix());
    out.bbox = Slic3r::BoundingBoxf3(world.min - corner, world.max - corner);

    const double margin = 0.001;
    if (out.bbox.min.x() < -margin || out.bbox.min.y() < -margin ||
        out.bbox.max.x() > bed_w + margin || out.bbox.max.y() > bed_h + margin) {
        std::ostringstream os;
        os << "text '" << params.name << "' reaches off plate '" << params.plate << "': it covers ["
           << out.bbox.min.x() << "," << out.bbox.min.y() << "..." << out.bbox.max.x() << "," << out.bbox.max.y()
           << "] of a " << bed_w << " x " << bed_h << " mm plate";
        throw PlacementFailure(os.str());
    }

    out.name           = params.name.empty() ? "Text" : params.name;   // the tool's own name
    out.plate          = params.plate;
    out.text           = text;
    out.face           = font.face;
    out.font_installed = font.installed;
    out.size_mm        = style.size_mm;
    if (const double cap = cap_height_mm(font.file, font.face, style); cap > 0.) out.cap_height_mm = cap;
    out.width_mm       = letters.size().x();
    out.height_mm      = letters.size().y();
    out.rotate_deg     = params.rotate_deg;
    out.mirror         = params.mirror;
    if (font.installed == false)
        out.notes.push_back("the font '" + font.face + "' is not installed on this computer; Bambu Studio here would "
                            "draw another one at the first edit");
    if (style.bold)
        out.notes.push_back("Bambu Studio may reset bold when the text is opened for editing, depending on the font "
                            "its Text tool used last; the letters then turn thin at the next edit");

    // 4. Nothing below fails.
    Slic3r::ModelObject* object = state.model.add_object();
    object->name = out.name;
    Slic3r::ModelVolume* part = object->add_volume(std::move(mesh), /*modify_to_center_geometry=*/false);
    part->calculate_convex_hull();
    part->name = out.name;
    part->set_text_info(info);
    if (params.filament != -1) object->config.set("extruder", params.filament);
    Slic3r::ModelInstance* instance = object->add_instance();
    instance->set_transformation(place);
    object->invalidate_bounding_box();

    const size_t loaded_id = next_loaded_id(state);
    instance->loaded_id    = loaded_id;
    pd->obj_inst_map[static_cast<int>(loaded_id)] = {0, static_cast<int>(loaded_id)};
    pd->objects_and_instances.push_back({static_cast<int>(state.model.objects.size()) - 1, 0});
    return out;
}

} // namespace bambu_cli
