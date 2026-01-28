# qtvm_dtbo.bzl
#
# Rule: generate_and_sign_qtvm_dtbo
# - Collect only *.dtbo files
# - Assign per-file IDs:
#     filenames containing '-vm-'    -> id=vm_id (default 45)
#     filenames containing '-oemvm-' -> id=oemvm_id (default 49)
#     others                         -> default_other_id (or fail if unknown_prefix == "fail")
# - Create qtvm_dtbo.img and AVB sign it

def _generate_and_sign_qtvm_dtbo_impl(ctx):
    # Final signed image
    out_img = ctx.actions.declare_file("{}/{}".format(ctx.attr.dtbos_target.label.name, ctx.attr.out_name))

    # Intermediate unsigned image
    unsigned_img = ctx.actions.declare_file("{}/{}.unsigned".format(ctx.attr.dtbos_target.label.name, ctx.attr.out_name))

    vm_dtbo = []
    oemvm_dtbo = []
    other_dtbo = []
    dtbo_inputs = []  # ONLY *.dtbo files go here; all else is ignored

    # Filter only *.dtbo; ignore everything else (including *.dtb) without error
    for f in ctx.files.dtbo_files:
        bn = f.basename
        if not bn.endswith(".dtbo"):
            # Ignore non-dtbo files silently
            continue

        dtbo_inputs.append(f)

        has_vm = "-vm-" in bn
        has_oemvm = "-oemvm-" in bn

        if has_vm and has_oemvm:
            if ctx.attr.ambiguous_policy == "fail":
                fail("DTBO filename matches both '-vm-' and '-oemvm-': %s" % bn)
            elif ctx.attr.ambiguous_policy == "prefer_vm":
                vm_dtbo.append(f)
            else:
                # prefer_oemvm
                oemvm_dtbo.append(f)
        elif has_oemvm:
            oemvm_dtbo.append(f)
        elif has_vm:
            vm_dtbo.append(f)
        else:
            other_dtbo.append(f)

    # Deterministic ordering
    vm_dtbo = sorted(vm_dtbo, key = lambda f: f.basename)
    oemvm_dtbo = sorted(oemvm_dtbo, key = lambda f: f.basename)
    other_dtbo = sorted(other_dtbo, key = lambda f: f.basename)

    if ctx.attr.require_nonempty and not (vm_dtbo or oemvm_dtbo or other_dtbo):
        fail("No .dtbo inputs were provided to %s " % ctx.label)

    if other_dtbo and ctx.attr.unknown_prefix == "fail":
        fail(
            "DTBOs with unknown naming (missing '-vm-' / '-oemvm-'): %s" %
            [f.basename for f in other_dtbo],
        )

    mk_args = ctx.actions.args()
    mk_args.add("create")
    mk_args.add(unsigned_img)

    # Global flags
    if ctx.attr.page_size:
        mk_args.add("--page_size={}".format(ctx.attr.page_size))

    if ctx.attr.additional_mkdtimg_flags:
        mk_args.add_all(ctx.attr.additional_mkdtimg_flags)

    # Per-entry arguments
    def _entry_id_for(basename):
        has_vm = "-vm-" in basename
        has_oemvm = "-oemvm-" in basename
        if has_vm and has_oemvm:
            if ctx.attr.ambiguous_policy == "fail":
                fail("DTBO filename matches both '-vm-' and '-oemvm-': %s" % basename)
            return ctx.attr.vm_id if ctx.attr.ambiguous_policy == "prefer_vm" else ctx.attr.oemvm_id
        if has_oemvm:
            return ctx.attr.oemvm_id
        if has_vm:
            return ctx.attr.vm_id
        if ctx.attr.unknown_prefix == "fail":
            fail("DTBO without '-vm-' / '-oemvm-': %s" % basename)
        return ctx.attr.default_other_id

    for f in dtbo_inputs:
        mk_args.add(f)
        mk_args.add("--id={}".format(_entry_id_for(f.basename)))

    ctx.actions.run(
        executable = ctx.executable.mkdtimg,
        inputs = dtbo_inputs,
        outputs = [unsigned_img],
        arguments = [mk_args],
        mnemonic = "MkQtvmDtboImg",
        progress_message = "mkdtimg: creating %s" % unsigned_img.short_path,
    )

    # --- Action 2: AVB-sign the image into final output ---
    # avbtool add_hash_footer modifies the file in place; copy unsigned -> final, then sign final.
    sign_cmd = """
set -e
cp "$1" "$2"
"$3" add_hash_footer \
  --image "$2" \
  --partition_name "$4" \
  --partition_size "$5" \
  --key "$6"
"""

    ctx.actions.run_shell(
        inputs = [unsigned_img, ctx.file.avb_key],
        tools = [ctx.executable.avbtool],
        outputs = [out_img],
        command = sign_cmd,
        arguments = [
            unsigned_img.path,
            out_img.path,
            ctx.executable.avbtool.path,
            ctx.attr.avb_partition_name,
            str(ctx.attr.avb_partition_size),
            ctx.file.avb_key.path,
        ],
        mnemonic = "AvbSignQtvmDtbo",
        progress_message = "avbtool: signing %s" % out_img.short_path,
    )

    return [DefaultInfo(files = depset([out_img]))]

generate_and_sign_qtvm_dtbo = rule(
    implementation = _generate_and_sign_qtvm_dtbo_impl,
    attrs = {
        # Accept anything; we filter to *.dtbo inside the implementation
        "dtbo_files": attr.label_list(allow_files = True),

        # mkdtimg (wrap as an executable label)
        "mkdtimg": attr.label(
            executable = True,
            cfg = "exec",
            allow_files = True,
            doc = "Executable label for mkdtimg.py (wrap with sh_binary/py_binary if needed).",
        ),

        # avbtool for add_hash_footer
        "avbtool": attr.label(
            executable = True,
            cfg = "exec",
            allow_files = True,
            doc = "Executable label for avbtool (wrap the Python script if needed).",
        ),

        # Private key for signing (.pem)
        "avb_key": attr.label(
            allow_single_file = True,
            doc = "PEM key used by avbtool add_hash_footer.",
        ),

        # Output (signed) image name
        "out_name": attr.string(default = "qtvm_dtbo.img"),

        # DTBO build target
        "dtbos_target": attr.label(mandatory = True),

        # mkdtimg flags
        "page_size": attr.int(default = 4096),
        "additional_mkdtimg_flags": attr.string_list(default = []),

        # AVB signing params (based on your working CLI)
        "avb_partition_name": attr.string(default = "qtvm_dtbo"),
        "avb_partition_size": attr.int(default = 5242880),

        # ID policy
        "vm_id": attr.int(default = 45),
        "oemvm_id": attr.int(default = 49),
        "default_other_id": attr.int(default = 49),

        # Behavior toggles
        "unknown_prefix": attr.string(
            default = "use_default",
            values = ["use_default", "fail"],
            doc = "If 'fail', files without '-vm-' / '-oemvm-' cause an error.",
        ),
        "ambiguous_policy": attr.string(
            default = "fail",
            values = ["fail", "prefer_vm", "prefer_oemvm"],
            doc = "How to handle filenames containing both '-vm-' and '-oemvm-'.",
        ),
        "require_nonempty": attr.bool(
            default = True,
            doc = "If true, fail when no .dtbo inputs remain (non-.dtbo are ignored).",
        ),
    },
    doc = "Generates qtvm_dtbo.img and AVB-signs it.",
)
