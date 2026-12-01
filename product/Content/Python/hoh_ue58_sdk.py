#!/usr/bin/env python3
"""Reusable Unreal Engine 5.8 Blueprint, CommonUI, and Asset Authoring SDK.

Distilled from production 3-chapter Action-RPG development on UE 5.8 so HoH
Developer roles never have to reinvent low-level UE 5.8 Python graph plumbing.

Can be used in two ways:
1. Imported directly inside an Unreal Editor Python execution environment
   (or staged into ``<UnrealProject>/Content/Python/hoh_ue58_sdk.py`` via
   ``tools/bin/hoh-ue58-sdk stage --project /path/to/Project``):
       import hoh_ue58_sdk as sdk
       bp = sdk.load_bp("/Game/Blueprints/BP_Hero")
       sdk.ensure_member_var(bp, "CurrentStamina", "float", default=100.0)
       g = sdk.BlueprintGraphBuilder(bp, "ConsumeStamina", reset=True)
       ...
       sdk.compile_and_save_bp(bp)
2. Invoked from the command line outside Unreal (`python3 ue58_blueprint_sdk.py ...`)
   to stage the SDK into a candidate project or emit ready-to-run templates.

Key UE 5.8 pitfalls handled automatically:
- Periodic ``unreal.collect_garbage()`` during synchronous graph editing (UE
  queues ``SystemLibrary.collect_garbage`` to end-of-frame, which synchronous
  Python batches never reach—causing transient node-spawner memory bloat).
- Promotable wildcard math/function pins: connected ``BlueprintGraphPin`` inputs
  are wired BEFORE literal string defaults so wildcard pins lock their concrete
  type first; ``vec()`` emits ``MakeVector`` to avoid UE 5.8 promotable vector
  literal collapse.
- Pure vs. impure ``execute``/``do`` pin chaining without triggering noisy
  ``FindExecutePin`` warnings on pure nodes.
- Duplicate ``K2Node_Event`` override deduplication (preventing duplicate
  ``Event Tick`` / ``Event BeginPlay`` nodes on template Blueprints).
- Reflected BlueprintSetter helpers (e.g. ``set_skeletal_mesh_skeleton`` via
  ``call_method('SetSkeleton', ...)`` where UE 5.8 marks ``skeleton`` read-only).
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import sys
from typing import Any, Iterable, Sequence

ENGINE_PREFIX = "/Script/Engine."
MATH_LIB = "/Script/Engine.KismetMathLibrary."
GAMEPLAY_STATICS = "/Script/Engine.GameplayStatics."


def _require_unreal() -> Any:
    try:
        import unreal  # type: ignore[import-not-found]
        return unreal
    except ImportError as exc:
        raise RuntimeError(
            "The 'unreal' Python module is only available inside UnrealEditor "
            "(via hoh-unreal mcp / PythonScriptPlugin). Use CLI subcommands "
            "('stage', 'snippet', 'inspect-import') when running outside UE."
        ) from exc


# ---------------------------------------------------------------------------
# 1. Blueprint Asset, Variable, Function Stub, and Compile/Save Helpers
# ---------------------------------------------------------------------------

def load_bp(asset_path: str) -> Any:
    unreal = _require_unreal()
    bp = unreal.EditorAssetLibrary.load_asset(asset_path)
    if bp is None:
        raise ValueError(f"Blueprint or asset not found: {asset_path}")
    return bp


def create_blueprint_once(
    name: str,
    folder: str,
    parent_class: Any = None,
) -> Any:
    """Create a Blueprint asset if it does not exist; fail loudly on partial state."""
    unreal = _require_unreal()
    full_path = f"{folder.rstrip('/')}/{name}"
    if unreal.EditorAssetLibrary.does_asset_exist(full_path):
        raise FileExistsError(
            f"Asset already exists at {full_path}; inspect before recreating"
        )
    factory = unreal.BlueprintFactory()
    factory.set_editor_property("parent_class", parent_class or unreal.Actor)
    created = unreal.AssetToolsHelpers.get_asset_tools().create_asset(
        name, folder, unreal.Blueprint, factory
    )
    if created is None:
        raise RuntimeError(f"Failed to create Blueprint {full_path}")
    return created


def create_savegame_blueprint_once(name: str, folder: str) -> Any:
    unreal = _require_unreal()
    return create_blueprint_once(name, folder, parent_class=unreal.SaveGame)


def ensure_member_var(
    bp: Any,
    name: str,
    kind: Any,
    *,
    default: Any = None,
    float_donor_bp: Any = None,
    float_donor_var: str = "",
) -> None:
    """Idempotently add a member variable to a Blueprint, compile, and set CDO default."""
    unreal = _require_unreal()
    bel = unreal.BlueprintEditorLibrary
    existing = {str(n).rsplit(".", 1)[-1] for n in bel.list_member_variable_names(bp)}
    if name not in existing:
        if isinstance(kind, str):
            if kind == "float" and float_donor_bp is not None and float_donor_var:
                pin_type = bel.get_member_variable_type(float_donor_bp, float_donor_var)
            elif kind.endswith("[]"):
                base = bel.get_basic_type_by_name(kind[:-2])
                pin_type = bel.get_array_type(base) if hasattr(bel, "get_array_type") else base
            else:
                # Note: in UE5 double/real vs float basic type names vary slightly;
                # 'real' or 'float' resolves through get_basic_type_by_name.
                pin_type = bel.get_basic_type_by_name(kind)
        else:
            pin_type = bel.get_object_reference_type(kind)
        if not bel.add_member_variable(bp, name, pin_type):
            raise RuntimeError(f"Failed to add member variable {name!r} on {bp.get_path_name()}")
    bel.compile_blueprint(bp)
    if default is not None:
        cdo = unreal.get_default_object(bp.generated_class())
        cdo.set_editor_property(name, default)
    unreal.collect_garbage()


def ensure_function_stubs(bp: Any, function_names: Sequence[str]) -> None:
    """Forward-declare empty function graphs so cross-Blueprint calls resolve cleanly."""
    unreal = _require_unreal()
    bel = unreal.BlueprintEditorLibrary
    for fn_name in function_names:
        if not bel.find_graph(bp, fn_name):
            bel.add_function_graph(bp, fn_name)
    unreal.collect_garbage()


def compile_and_save_bp(bp: Any) -> str:
    """Compile Blueprint, assert BS_UP_TO_DATE, save package, and collect garbage."""
    unreal = _require_unreal()
    bel = unreal.BlueprintEditorLibrary
    eal = unreal.EditorAssetLibrary
    bel.compile_blueprint(bp)
    status = bp.get_editor_property("status")
    if status != unreal.BlueprintStatus.BS_UP_TO_DATE:
        raise RuntimeError(
            f"Blueprint {bp.get_path_name()} failed clean compile: status={status}"
        )
    if not eal.save_loaded_asset(bp, only_if_is_dirty=False):
        raise RuntimeError(f"Failed to save compiled Blueprint {bp.get_path_name()}")
    unreal.collect_garbage()
    return str(bp.get_path_name())


# ---------------------------------------------------------------------------
# 2. Deterministic UE 5.8 Blueprint Graph Builder
# ---------------------------------------------------------------------------

class BlueprintGraphBuilder:
    """High-reliability wrapper around UE 5.8 BlueprintGraphEditor."""

    _wire_counter: int = 0

    def __init__(self, bp: Any, graph_name: str, *, reset: bool = False) -> None:
        unreal = _require_unreal()
        self._unreal = unreal
        self.bp = bp
        bel = unreal.BlueprintEditorLibrary
        unreal.collect_garbage()
        graph = bel.find_graph(bp, graph_name)
        if not graph:
            graph = bel.add_function_graph(bp, graph_name)
        self.graph = graph
        self.editor = unreal.BlueprintGraphEditor.get_graph_editor(graph)
        self.flow: Any = None
        if reset:
            preserved = {"K2Node_FunctionEntry", "K2Node_FunctionResult"}
            removable = [
                n for n in self.editor.list_all_nodes()
                if n.get_class().get_name() not in preserved
            ]
            for start in range(0, len(removable), 32):
                self.editor.remove_nodes(removable[start : start + 32])
                unreal.collect_garbage()
        if graph_name != "EventGraph":
            self.flow = self.editor.find_graph_entry_pin()

    def wire(self, pin: Any, value: Any) -> None:
        unreal = self._unreal
        if pin is None or not pin.is_valid():
            raise ValueError("Attempted to wire an invalid/missing BlueprintGraphPin")
        if isinstance(value, unreal.BlueprintGraphPin):
            if not value.try_create_connection(pin):
                raise RuntimeError(
                    f"Pin connection failed: {value.get_pin_name()} -> {pin.get_pin_name()}"
                )
        else:
            text = str(value).lower() if isinstance(value, bool) else str(value)
            if not pin.set_pin_value(text):
                raise RuntimeError(
                    f"Failed setting literal {text!r} on pin {pin.get_pin_name()}"
                )
        BlueprintGraphBuilder._wire_counter += 1
        if BlueprintGraphBuilder._wire_counter % 64 == 0:
            unreal.collect_garbage()

    def chain(self, node: Any) -> Any:
        execute = next(
            (
                p for p in node.list_input_pins()
                if str(p.get_pin_name()) in ("execute", "do")
            ),
            None,
        )
        if execute is not None and execute.is_valid():
            if self.flow is None or not self.flow.try_create_connection(execute):
                raise RuntimeError(f"Failed chaining execution into {node.get_name()}")
            self.flow = node.find_then_pin()
        return node

    def event(self, name: str) -> Any:
        """Bind or reuse an EventGraph event override without creating duplicate Tick/BeginPlay nodes."""
        unreal = self._unreal
        bel = unreal.BlueprintEditorLibrary
        normalized = "".join(c for c in name if c.isalnum()).lower()
        expected = "event" + normalized.removeprefix("receive")
        matches = [
            n for n in self.editor.list_all_nodes()
            if n.get_class().get_name() == "K2Node_Event"
            and "".join(c for c in n.get_node_title() if c.isalnum()).lower() == expected
        ]
        existing = matches[0] if matches else self.editor.find_event_node(name)
        if existing:
            duplicates = [
                n for n in self.editor.list_all_nodes()
                if n != existing
                and n.get_class() == existing.get_class()
                and n.get_node_title() == existing.get_node_title()
            ]
            if duplicates:
                self.editor.remove_nodes(duplicates)
            self.flow = existing.find_then_pin()
            self.flow.break_pin_links()
            return existing
        node = bel.add_event_override(self.bp, name, unreal.IntPoint(0, 0))
        if node is None:
            raise RuntimeError(f"Failed adding event override: {name}")
        self.flow = node.find_then_pin()
        self.flow.break_pin_links()
        return node

    def call(self, function_path: str, **values: Any) -> Any:
        unreal = self._unreal
        node = self.editor.add_call_function_node(function_path)
        if node is None:
            raise RuntimeError(f"Failed adding call function node: {function_path}")
        # Wire connected BlueprintGraphPins BEFORE textual literals so UE 5.8
        # promotable wildcard pins lock their concrete type first.
        ordered = sorted(
            values.items(),
            key=lambda pair: not isinstance(pair[1], unreal.BlueprintGraphPin),
        )
        for pin_name, val in ordered:
            self.wire(node.find_input_pin(pin_name), val)
        self.chain(node)
        return node

    def result(self, function_path: str, **values: Any) -> Any:
        return self.call(function_path, **values).find_result_pin()

    def math(self, function_name: str, **values: Any) -> Any:
        return self.result(MATH_LIB + function_name, **values)

    def vec(self, x: Any = 0.0, y: Any = 0.0, z: Any = 0.0) -> Any:
        """Emit MakeVector explicitly to prevent UE 5.8 promotable vector literal collapse."""
        return self.math("MakeVector", X=x, Y=y, Z=z)

    def get(self, name: str, target: Any = None, owner: str = "") -> Any:
        node = self.editor.add_get_member_variable_node(name, owner)
        if target is not None:
            self.wire(node.find_self_pin(), target)
        return node.find_output_pin(name)

    def set(self, name: str, value: Any, target: Any = None, owner: str = "") -> Any:
        node = self.editor.add_set_member_variable_node(name, owner)
        if target is not None:
            self.wire(node.find_self_pin(), target)
        self.wire(node.find_input_pin(name), value)
        self.chain(node)
        return node

    def branch(self, condition: Any) -> Any:
        """Add a Branch node, advance flow along 'then', and return the 'else' pin."""
        node = self.editor.add_branch_node()
        self.wire(node.find_input_pin("Condition"), condition)
        self.chain(node)
        self.flow = node.find_then_pin()
        return node.find_output_pin("else")

    def cast(self, class_short_name: str, obj_pin: Any) -> Any:
        unreal = self._unreal
        node = self.editor.create_node_from_name(
            f"Utilities|Casting|CastTo{class_short_name}",
            unreal.Vector2D(0, 0),
            [],
        )
        if node is None:
            raise RuntimeError(f"Failed creating CastTo{class_short_name} node")
        self.wire(node.find_input_pin("Object"), obj_pin)
        self.chain(node)
        return next(
            p for p in node.list_output_pins() if str(p.get_pin_name()).startswith("As")
        )

    def invoke_bp(self, bp_asset_path: str, func_name: str, target: Any = None, **values: Any) -> Any:
        if target is not None:
            values["self"] = target
        cls_name = bp_asset_path.rsplit("/", 1)[-1] + "_C"
        return self.call(f"{bp_asset_path}.{cls_name}.{func_name}", **values)


# ---------------------------------------------------------------------------
# 3. CommonUI WidgetTree & Skeletal Retarget / Mount Helpers
# ---------------------------------------------------------------------------

def find_widget_in_tree(widget_bp: Any, widget_name: str) -> Any:
    """Locate a UWidget inside a UWidgetBlueprint's WidgetTree by object path."""
    unreal = _require_unreal()
    prefix = f"{widget_bp.get_path_name()}:WidgetTree."
    return unreal.find_object(None, prefix + widget_name)


def collapse_widgets(widget_bp: Any, widget_names: Iterable[str]) -> list[str]:
    """Collapse unused template widgets cleanly without breaking Blueprint bindings."""
    unreal = _require_unreal()
    collapsed: list[str] = []
    for name in widget_names:
        w = find_widget_in_tree(widget_bp, name)
        if w is not None:
            w.set_visibility(unreal.SlateVisibility.COLLAPSED)
            collapsed.append(name)
    return collapsed


def register_temp_mount_point(mount_alias: str, content_dir: str | Path) -> None:
    """Register a temporary package mount point (e.g. '/RefPack/') for read-only asset decoding."""
    unreal = _require_unreal()
    alias = "/" + mount_alias.strip("/") + "/"
    posix_dir = Path(content_dir).as_posix().rstrip("/") + "/"
    unreal.SystemLibrary.execute_console_command(
        None, f"PackageName.RegisterMountPoint {alias} {posix_dir}"
    )


def set_skeletal_mesh_skeleton(skeletal_mesh: Any, skeleton: Any) -> None:
    """Assign a USkeleton on UE 5.8 where the Python property is read-only."""
    skeletal_mesh.call_method("SetSkeleton", args=(skeleton,))


# ---------------------------------------------------------------------------
# 4. Offline / Host-Side Package Integrity & SDK Staging CLI
# ---------------------------------------------------------------------------

def inspect_directory_import(source_dir: Path, destination_dir: Path) -> dict[str, Any]:
    """Read-only SHA-256 parity check between a source asset folder and destination Content subfolder."""
    source_dir = Path(source_dir)
    destination_dir = Path(destination_dir)
    if not source_dir.is_dir():
        return {"ok": False, "error": f"source_missing: {source_dir}"}
    missing: list[str] = []
    different: list[str] = []
    matched_count = 0
    total_bytes = 0
    for src_file in sorted(p for p in source_dir.rglob("*") if p.is_file()):
        rel = src_file.relative_to(source_dir)
        dst_file = destination_dir / rel
        sz = src_file.stat().st_size
        total_bytes += sz
        if not dst_file.is_file():
            missing.append(rel.as_posix())
            continue
        if dst_file.stat().st_size != sz or (
            hashlib.sha256(src_file.read_bytes()).hexdigest()
            != hashlib.sha256(dst_file.read_bytes()).hexdigest()
        ):
            different.append(rel.as_posix())
            continue
        matched_count += 1
    return {
        "ok": not missing and not different,
        "source": str(source_dir),
        "destination": str(destination_dir),
        "matched_files": matched_count,
        "total_bytes": total_bytes,
        "missing": missing,
        "different": different,
    }


def stage_sdk_into_project(project_dir: Path) -> dict[str, Any]:
    """Copy this SDK into <Project>/Content/Python/hoh_ue58_sdk.py (auto-on-sys.path in UE Python)."""
    project_dir = Path(project_dir).resolve()
    uprojects = list(project_dir.glob("*.uproject"))
    if len(uprojects) != 1:
        raise ValueError(
            f"Expected exactly one .uproject in {project_dir}, found {len(uprojects)}"
        )
    target_dir = project_dir / "Content" / "Python"
    target_dir.mkdir(parents=True, exist_ok=True)
    target_file = target_dir / "hoh_ue58_sdk.py"
    this_file = Path(__file__).resolve()
    shutil.copy2(this_file, target_file)
    digest = hashlib.sha256(target_file.read_bytes()).hexdigest()
    return {
        "ok": True,
        "project": str(project_dir),
        "uproject": uprojects[0].name,
        "staged_sdk": str(target_file),
        "sha256": digest,
        "import_hint": "import hoh_ue58_sdk as sdk  # Content/Python is on sys.path in UE PythonScriptPlugin",
    }


SNIPPET_TEMPLATE = '''"""Example UE 5.8 deterministic Blueprint authoring script using hoh_ue58_sdk."""
import sys
from pathlib import Path
import unreal

py_dir = str(Path(unreal.Paths.project_content_dir()) / "Python")
if py_dir not in sys.path:
    sys.path.insert(0, py_dir)
import hoh_ue58_sdk as sdk

bp = sdk.load_bp("/Game/Blueprints/BP_ExampleActor")
sdk.ensure_member_var(bp, "IsActivated", "bool", default=False)
sdk.ensure_function_stubs(bp, ["ActivateAnchor"])

g = sdk.BlueprintGraphBuilder(bp, "ActivateAnchor", reset=True)
already = g.branch(g.math("Not_PreBool", A=g.get("IsActivated")))
g.set("IsActivated", True)
saved_path = sdk.compile_and_save_bp(bp)
print("COMPILED_AND_SAVED:", saved_path)
'''


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="cmd", required=True)

    p_stage = sub.add_parser("stage", help="Stage hoh_ue58_sdk.py into <Project>/Content/Python/")
    p_stage.add_argument("--project", type=Path, required=True, help="Unreal project root containing *.uproject")

    sub.add_parser("snippet", help="Print a ready-to-adapt UE 5.8 Python authoring snippet")

    p_inspect = sub.add_parser("inspect-import", help="Verify SHA-256 parity of an adopted asset directory")
    p_inspect.add_argument("--source", type=Path, required=True)
    p_inspect.add_argument("--destination", type=Path, required=True)

    args = parser.parse_args(list(argv) if argv is not None else None)
    if args.cmd == "stage":
        print(json.dumps(stage_sdk_into_project(args.project), indent=2))
        return 0
    if args.cmd == "snippet":
        sys.stdout.write(SNIPPET_TEMPLATE)
        return 0
    if args.cmd == "inspect-import":
        report = inspect_directory_import(args.source, args.destination)
        print(json.dumps(report, indent=2))
        return 0 if report["ok"] else 1
    return 2


if __name__ == "__main__":
    raise SystemExit(main())
