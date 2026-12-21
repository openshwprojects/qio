#!/usr/bin/env python3
"""
generate_vulkan_spirv.py - Self-contained Vulkan 1.0 SPIR-V 1.0 shader generator for Qio.

Emits spec-compliant SPIR-V 1.0 (.spv) vertex and fragment shaders under game/baseqio/spirv/
matching code/renderer/backEndShared/rbUniformData.h (rbUniformBuffer_s at set=0, binding=0,
and combined image samplers at set=0, binding=1..13) for all 7 Qio shader families:
  - genericShader
  - perPixelLighting
  - cubeMapShader
  - blendMap
  - shader2D
  - depthPass
  - showNormalColors
"""

import os
import struct

# PermFlags matching rbPermFlags_e in rbUniformData.h
RBPF_HAS_LIGHTMAP          = (1 << 0)
RBPF_ONLY_LIGHTMAP         = (1 << 1)
RBPF_HAS_VERTEX_COLORS     = (1 << 2)
RBPF_HAS_TEXGEN_ENV        = (1 << 3)
RBPF_HAS_ALPHAFUNC         = (1 << 4)
RBPF_HAS_MATERIAL_COLOR    = (1 << 5)
RBPF_HAS_BUMP_MAP          = (1 << 6)
RBPF_HAS_BUMP_HEIGHT_MAP   = (1 << 7)
RBPF_HAS_HEIGHT_MAP        = (1 << 8)
RBPF_HAS_DELUXEMAP         = (1 << 9)
RBPF_HAS_SPECULAR_MAP      = (1 << 10)
RBPF_HAS_SUNLIGHT          = (1 << 11)
RBPF_HAS_DIR_SHADOW_MAP    = (1 << 12)
RBPF_HAS_SHADOW_LOD1       = (1 << 13)
RBPF_HAS_SHADOW_LOD2       = (1 << 14)
RBPF_HAS_MIN_SHADOW        = (1 << 15)
RBPF_ENABLE_SHADOW_BLUR    = (1 << 16)
RBPF_IS_SPOTLIGHT          = (1 << 17)
RBPF_SPOT_SHADOW_MAP       = (1 << 18)
RBPF_POINT_SHADOW_MAP      = (1 << 19)
RBPF_IS_TWO_SIDED          = (1 << 20)
RBPF_HAS_LIGHT_COLOR       = (1 << 21)
RBPF_HAS_CLIP_PLANE        = (1 << 22)
RBPF_HAS_BLEND_BOX         = (1 << 23)
RBPF_SKIP_SPECULAR         = (1 << 24)
RBPF_IGNORE_ANGLE_FACTOR   = (1 << 25)
RBPF_IGNORE_DIST_FACTOR    = (1 << 26)
RBPF_SHOW_SPLITS           = (1 << 27)
RBPF_SHOW_SPOT_SHADOWS     = (1 << 28)
RBPF_SHOW_POINT_SHADOWS    = (1 << 29)

# Storage classes
SC_UNIFORM_CONSTANT = 0
SC_INPUT            = 1
SC_UNIFORM          = 2
SC_OUTPUT           = 3
SC_FUNCTION         = 7

# Decorations
DEC_BLOCK          = 2
DEC_ARRAY_STRIDE   = 6
DEC_BUILTIN        = 11
DEC_LOCATION       = 30
DEC_BINDING        = 33
DEC_DESCRIPTOR_SET = 34
DEC_OFFSET         = 35

BUILTIN_POSITION = 0

# GLSL.std.450 extended ops
GLSL_FABS         = 4
GLSL_POW          = 26
GLSL_EXP2         = 29
GLSL_SQRT         = 31
GLSL_INVERSE_SQRT = 32
GLSL_FMIN         = 37
GLSL_FMAX         = 40
GLSL_FCLAMP       = 43
GLSL_LENGTH       = 66
GLSL_REFLECT      = 71


def encode_str(s):
    b = s.encode("utf-8") + b"\x00"
    while len(b) % 4 != 0:
        b += b"\x00"
    return list(struct.unpack("<" + "I" * (len(b) // 4), b))


def inst(opcode, operands=()):
    words = [(len(operands) + 1) << 16 | opcode]
    words.extend(operands)
    return words


def f32_bits(val):
    return struct.unpack("<I", struct.pack("<f", float(val)))[0]


def i32_bits(val):
    return int(val) & 0xFFFFFFFF


class SpirvBuilder:
    def __init__(self, is_fragment):
        self.is_fragment = is_fragment
        self.next_id = 1
        self.glsl_ext = self.alloc_id()

        self.decorations = []
        self.types_consts_globals = []
        self.type_cache = {}
        self.const_cache = {}
        self.interface_vars = []

        self.fn_local_vars = []
        self.fn_body = []
        self.block_terminated = False

        # Predeclare core scalar & vector types
        self.t_void = self.type_void()
        self.t_bool = self.type_bool()
        self.t_int = self.type_int(32, 1)
        self.t_uint = self.type_int(32, 0)
        self.t_float = self.type_float(32)
        self.t_vec2 = self.type_vec(self.t_float, 2)
        self.t_vec3 = self.type_vec(self.t_float, 3)
        self.t_vec4 = self.type_vec(self.t_float, 4)
        self.t_uvec4 = self.type_vec(self.t_uint, 4)
        self.t_fn_void = self.type_func(self.t_void, ())

        # UBO: struct QioUniforms { vec4 u_f[59]; uvec4 u_perm; } at set=0, binding=0
        c59 = self.const_u32(59)
        self.t_arr_vec4_59 = self.alloc_id()
        self.types_consts_globals.extend(inst(28, [self.t_arr_vec4_59, self.t_vec4, c59]))
        self.decorate(self.t_arr_vec4_59, DEC_ARRAY_STRIDE, [16])

        self.t_ubo_struct = self.alloc_id()
        self.types_consts_globals.extend(inst(30, [self.t_ubo_struct, self.t_arr_vec4_59, self.t_uvec4]))
        self.decorate(self.t_ubo_struct, DEC_BLOCK)
        self.member_decorate(self.t_ubo_struct, 0, DEC_OFFSET, [0])
        self.member_decorate(self.t_ubo_struct, 1, DEC_OFFSET, [944])

        self.t_ptr_ubo = self.type_ptr(SC_UNIFORM, self.t_ubo_struct)
        self.t_ptr_u_vec4 = self.type_ptr(SC_UNIFORM, self.t_vec4)
        self.t_ptr_u_uvec4 = self.type_ptr(SC_UNIFORM, self.t_uvec4)
        self.t_ptr_u_uint = self.type_ptr(SC_UNIFORM, self.t_uint)

        self.v_ubo = self.alloc_id()
        self.types_consts_globals.extend(inst(59, [self.t_ptr_ubo, self.v_ubo, SC_UNIFORM]))
        self.decorate(self.v_ubo, DEC_DESCRIPTOR_SET, [0])
        self.decorate(self.v_ubo, DEC_BINDING, [0])

        # Image & sampler types
        self.t_img2d = self.alloc_id()
        self.types_consts_globals.extend(inst(25, [self.t_img2d, self.t_float, 1, 0, 0, 0, 1, 0]))
        self.t_samp2d = self.alloc_id()
        self.types_consts_globals.extend(inst(27, [self.t_samp2d, self.t_img2d]))
        self.t_ptr_samp2d = self.type_ptr(SC_UNIFORM_CONSTANT, self.t_samp2d)

        self.t_imgcube = self.alloc_id()
        self.types_consts_globals.extend(inst(25, [self.t_imgcube, self.t_float, 3, 0, 0, 0, 1, 0]))
        self.t_sampcube = self.alloc_id()
        self.types_consts_globals.extend(inst(27, [self.t_sampcube, self.t_imgcube]))
        self.t_ptr_sampcube = self.type_ptr(SC_UNIFORM_CONSTANT, self.t_sampcube)

        self.samplers = {}

    def alloc_id(self):
        r = self.next_id
        self.next_id += 1
        return r

    def decorate(self, target, dec, literals=()):
        self.decorations.extend(inst(71, [target, dec] + list(literals)))

    def member_decorate(self, struct_t, member, dec, literals=()):
        self.decorations.extend(inst(72, [struct_t, member, dec] + list(literals)))

    def type_void(self):
        k = ("void",)
        if k not in self.type_cache:
            tid = self.alloc_id()
            self.types_consts_globals.extend(inst(19, [tid]))
            self.type_cache[k] = tid
        return self.type_cache[k]

    def type_bool(self):
        k = ("bool",)
        if k not in self.type_cache:
            tid = self.alloc_id()
            self.types_consts_globals.extend(inst(20, [tid]))
            self.type_cache[k] = tid
        return self.type_cache[k]

    def type_int(self, width, signed):
        k = ("int", width, signed)
        if k not in self.type_cache:
            tid = self.alloc_id()
            self.types_consts_globals.extend(inst(21, [tid, width, signed]))
            self.type_cache[k] = tid
        return self.type_cache[k]

    def type_float(self, width):
        k = ("float", width)
        if k not in self.type_cache:
            tid = self.alloc_id()
            self.types_consts_globals.extend(inst(22, [tid, width]))
            self.type_cache[k] = tid
        return self.type_cache[k]

    def type_vec(self, comp_t, count):
        k = ("vec", comp_t, count)
        if k not in self.type_cache:
            tid = self.alloc_id()
            self.types_consts_globals.extend(inst(23, [tid, comp_t, count]))
            self.type_cache[k] = tid
        return self.type_cache[k]

    def type_ptr(self, sc, elem_t):
        k = ("ptr", sc, elem_t)
        if k not in self.type_cache:
            tid = self.alloc_id()
            self.types_consts_globals.extend(inst(32, [tid, sc, elem_t]))
            self.type_cache[k] = tid
        return self.type_cache[k]

    def type_func(self, ret_t, params):
        k = ("fn", ret_t, tuple(params))
        if k not in self.type_cache:
            tid = self.alloc_id()
            self.types_consts_globals.extend(inst(33, [tid, ret_t] + list(params)))
            self.type_cache[k] = tid
        return self.type_cache[k]

    def const_bool(self, val):
        k = ("b", bool(val))
        if k not in self.const_cache:
            cid = self.alloc_id()
            self.types_consts_globals.extend(inst(41 if val else 42, [self.t_bool, cid]))
            self.const_cache[k] = cid
        return self.const_cache[k]

    def const_i32(self, val):
        bits = i32_bits(val)
        k = ("i", bits)
        if k not in self.const_cache:
            cid = self.alloc_id()
            self.types_consts_globals.extend(inst(43, [self.t_int, cid, bits]))
            self.const_cache[k] = cid
        return self.const_cache[k]

    def const_u32(self, val):
        bits = int(val) & 0xFFFFFFFF
        k = ("u", bits)
        if k not in self.const_cache:
            cid = self.alloc_id()
            self.types_consts_globals.extend(inst(43, [self.t_uint, cid, bits]))
            self.const_cache[k] = cid
        return self.const_cache[k]

    def const_f32(self, val):
        bits = f32_bits(val)
        k = ("f", bits)
        if k not in self.const_cache:
            cid = self.alloc_id()
            self.types_consts_globals.extend(inst(43, [self.t_float, cid, bits]))
            self.const_cache[k] = cid
        return self.const_cache[k]

    def const_vec2(self, x, y):
        cx, cy = self.const_f32(x), self.const_f32(y)
        k = ("v2", cx, cy)
        if k not in self.const_cache:
            cid = self.alloc_id()
            self.types_consts_globals.extend(inst(44, [self.t_vec2, cid, cx, cy]))
            self.const_cache[k] = cid
        return self.const_cache[k]

    def const_vec3(self, x, y, z):
        cx, cy, cz = self.const_f32(x), self.const_f32(y), self.const_f32(z)
        k = ("v3", cx, cy, cz)
        if k not in self.const_cache:
            cid = self.alloc_id()
            self.types_consts_globals.extend(inst(44, [self.t_vec3, cid, cx, cy, cz]))
            self.const_cache[k] = cid
        return self.const_cache[k]

    def const_vec4(self, x, y, z, w):
        cx, cy, cz, cw = self.const_f32(x), self.const_f32(y), self.const_f32(z), self.const_f32(w)
        k = ("v4", cx, cy, cz, cw)
        if k not in self.const_cache:
            cid = self.alloc_id()
            self.types_consts_globals.extend(inst(44, [self.t_vec4, cid, cx, cy, cz, cw]))
            self.const_cache[k] = cid
        return self.const_cache[k]

    def add_input(self, type_id, location):
        pt = self.type_ptr(SC_INPUT, type_id)
        vid = self.alloc_id()
        self.types_consts_globals.extend(inst(59, [pt, vid, SC_INPUT]))
        self.decorate(vid, DEC_LOCATION, [location])
        self.interface_vars.append(vid)
        return vid

    def add_output(self, type_id, location=None, builtin=None):
        pt = self.type_ptr(SC_OUTPUT, type_id)
        vid = self.alloc_id()
        self.types_consts_globals.extend(inst(59, [pt, vid, SC_OUTPUT]))
        if location is not None:
            self.decorate(vid, DEC_LOCATION, [location])
        if builtin is not None:
            self.decorate(vid, DEC_BUILTIN, [builtin])
        self.interface_vars.append(vid)
        return vid

    def get_sampler(self, slot, is_cube=False):
        # slot is RB_TEXSLOT_* (0..12) -> Vulkan descriptor binding = slot + 1
        if slot not in self.samplers:
            pt = self.t_ptr_sampcube if is_cube else self.t_ptr_samp2d
            vid = self.alloc_id()
            self.types_consts_globals.extend(inst(59, [pt, vid, SC_UNIFORM_CONSTANT]))
            self.decorate(vid, DEC_DESCRIPTOR_SET, [0])
            self.decorate(vid, DEC_BINDING, [slot + 1])
            self.samplers[slot] = (vid, is_cube)
        return self.samplers[slot][0]

    def local_var(self, type_id, init_val=None):
        pt = self.type_ptr(SC_FUNCTION, type_id)
        vid = self.alloc_id()
        self.fn_local_vars.extend(inst(59, [pt, vid, SC_FUNCTION]))
        if init_val is not None:
            self.store(vid, init_val)
        return vid

    def emit(self, opcode, operands):
        self.fn_body.extend(inst(opcode, operands))

    def emit_op(self, res_t, opcode, operands):
        rid = self.alloc_id()
        self.fn_body.extend(inst(opcode, [res_t, rid] + list(operands)))
        return rid

    def ext(self, res_t, ext_op, operands):
        rid = self.alloc_id()
        self.fn_body.extend(inst(12, [res_t, rid, self.glsl_ext, ext_op] + list(operands)))
        return rid

    def load(self, res_t, ptr):
        return self.emit_op(res_t, 61, [ptr])

    def store(self, ptr, val):
        self.emit(62, [ptr, val])

    def extract(self, res_t, comp, idx):
        return self.emit_op(res_t, 81, [comp, idx])

    def shuffle(self, res_t, v1, v2, comps):
        return self.emit_op(res_t, 79, [v1, v2] + list(comps))

    def xyz(self, v4):
        return self.shuffle(self.t_vec3, v4, v4, [0, 1, 2])

    def xy(self, v):
        return self.shuffle(self.t_vec2, v, v, [0, 1])

    def zw(self, v4):
        return self.shuffle(self.t_vec2, v4, v4, [2, 3])

    def construct(self, res_t, parts):
        return self.emit_op(res_t, 80, parts)

    def vec4_from_vec3_w(self, v3, w_id):
        x = self.extract(self.t_float, v3, 0)
        y = self.extract(self.t_float, v3, 1)
        z = self.extract(self.t_float, v3, 2)
        return self.construct(self.t_vec4, [x, y, z, w_id])

    def ubo_vec4(self, index):
        c0 = self.const_i32(0)
        ci = self.const_i32(index)
        ptr = self.emit_op(self.t_ptr_u_vec4, 65, [self.v_ubo, c0, ci])
        return self.load(self.t_vec4, ptr)

    def ubo_perm_comp(self, comp_idx):
        c1 = self.const_i32(1)
        cc = self.const_i32(comp_idx)
        ptr = self.emit_op(self.t_ptr_u_uint, 65, [self.v_ubo, c1, cc])
        return self.load(self.t_uint, ptr)

    def has_perm(self, bit_mask):
        pf = self.ubo_perm_comp(0)
        masked = self.emit_op(self.t_uint, 199, [pf, self.const_u32(bit_mask)])
        return self.emit_op(self.t_bool, 171, [masked, self.const_u32(0)])

    def mul_mat4_vec4(self, col0_idx, v4):
        c0 = self.ubo_vec4(col0_idx + 0)
        c1 = self.ubo_vec4(col0_idx + 1)
        c2 = self.ubo_vec4(col0_idx + 2)
        c3 = self.ubo_vec4(col0_idx + 3)
        vx = self.extract(self.t_float, v4, 0)
        vy = self.extract(self.t_float, v4, 1)
        vz = self.extract(self.t_float, v4, 2)
        vw = self.extract(self.t_float, v4, 3)
        r0 = self.emit_op(self.t_vec4, 142, [c0, vx])
        r1 = self.emit_op(self.t_vec4, 142, [c1, vy])
        r2 = self.emit_op(self.t_vec4, 142, [c2, vz])
        r3 = self.emit_op(self.t_vec4, 142, [c3, vw])
        s01 = self.emit_op(self.t_vec4, 129, [r0, r1])
        s23 = self.emit_op(self.t_vec4, 129, [r2, r3])
        return self.emit_op(self.t_vec4, 129, [s01, s23])

    def mul_mat3_vec3(self, col0_idx, v3):
        c0 = self.xyz(self.ubo_vec4(col0_idx + 0))
        c1 = self.xyz(self.ubo_vec4(col0_idx + 1))
        c2 = self.xyz(self.ubo_vec4(col0_idx + 2))
        vx = self.extract(self.t_float, v3, 0)
        vy = self.extract(self.t_float, v3, 1)
        vz = self.extract(self.t_float, v3, 2)
        r0 = self.emit_op(self.t_vec3, 142, [c0, vx])
        r1 = self.emit_op(self.t_vec3, 142, [c1, vy])
        r2 = self.emit_op(self.t_vec3, 142, [c2, vz])
        return self.emit_op(self.t_vec3, 129, [self.emit_op(self.t_vec3, 129, [r0, r1]), r2])

    def transform_tc(self, tc_v2):
        x = self.extract(self.t_float, tc_v2, 0)
        y = self.extract(self.t_float, tc_v2, 1)
        v4 = self.construct(self.t_vec4, [x, y, self.const_f32(0.0), self.const_f32(1.0)])
        r4 = self.mul_mat4_vec4(16, v4)
        return self.xy(r4)

    def safe_normalize3(self, v3):
        d2 = self.emit_op(self.t_float, 148, [v3, v3])
        clamped = self.ext(self.t_float, GLSL_FMAX, [d2, self.const_f32(1e-12)])
        inv = self.ext(self.t_float, GLSL_INVERSE_SQRT, [clamped])
        return self.emit_op(self.t_vec3, 142, [v3, inv])

    def calc_env_tc(self, pos3, norm3):
        view_orig = self.xyz(self.ubo_vec4(44))
        diff = self.emit_op(self.t_vec3, 131, [view_orig, pos3])
        dir_v = self.safe_normalize3(diff)
        nd = self.emit_op(self.t_float, 148, [norm3, dir_v])
        two_nd = self.emit_op(self.t_float, 133, [self.const_f32(2.0), nd])
        scaled_n = self.emit_op(self.t_vec3, 142, [norm3, two_nd])
        refl = self.emit_op(self.t_vec3, 131, [scaled_n, dir_v])
        ry = self.extract(self.t_float, refl, 1)
        rz = self.extract(self.t_float, refl, 2)
        c05 = self.const_f32(0.5)
        u = self.emit_op(self.t_float, 129, [c05, self.emit_op(self.t_float, 133, [ry, c05])])
        v = self.emit_op(self.t_float, 131, [c05, self.emit_op(self.t_float, 133, [rz, c05])])
        return self.construct(self.t_vec2, [u, v])

    def sample2d(self, slot, uv):
        sv = self.get_sampler(slot, False)
        s = self.load(self.t_samp2d, sv)
        return self.emit_op(self.t_vec4, 87, [s, uv])

    def sample2d_lod0(self, slot, uv):
        sv = self.get_sampler(slot, False)
        s = self.load(self.t_samp2d, sv)
        return self.emit_op(self.t_vec4, 88, [s, uv, 0x2, self.const_f32(0.0)])

    def sample_cube(self, slot, dir3):
        sv = self.get_sampler(slot, True)
        s = self.load(self.t_sampcube, sv)
        return self.emit_op(self.t_vec4, 87, [s, dir3])

    def sample_shadow_r(self, slot, uv):
        c = self.sample2d_lod0(slot, uv)
        return self.extract(self.t_float, c, 0)

    def if_then(self, cond_id, body_cb):
        lbl_then = self.alloc_id()
        lbl_merge = self.alloc_id()
        self.emit(247, [lbl_merge, 0])
        self.emit(250, [cond_id, lbl_then, lbl_merge])
        self.emit(248, [lbl_then])
        self.block_terminated = False
        body_cb()
        if not self.block_terminated:
            self.emit(249, [lbl_merge])
        self.emit(248, [lbl_merge])
        self.block_terminated = False

    def if_else(self, cond_id, then_cb, else_cb):
        lbl_then = self.alloc_id()
        lbl_else = self.alloc_id()
        lbl_merge = self.alloc_id()
        self.emit(247, [lbl_merge, 0])
        self.emit(250, [cond_id, lbl_then, lbl_else])
        self.emit(248, [lbl_then])
        self.block_terminated = False
        then_cb()
        if not self.block_terminated:
            self.emit(249, [lbl_merge])
        self.emit(248, [lbl_else])
        self.block_terminated = False
        else_cb()
        if not self.block_terminated:
            self.emit(249, [lbl_merge])
        self.emit(248, [lbl_merge])
        self.block_terminated = False

    def kill(self):
        self.emit(252, [])
        self.block_terminated = True

    def apply_clip_plane(self, world_pos3):
        cond = self.has_perm(RBPF_HAS_CLIP_PLANE)
        def do_clip():
            cp = self.ubo_vec4(52)
            cp_n = self.xyz(cp)
            cp_w = self.extract(self.t_float, cp, 3)
            d = self.emit_op(self.t_float, 129, [self.emit_op(self.t_float, 148, [world_pos3, cp_n]), cp_w])
            neg = self.emit_op(self.t_bool, 184, [d, self.const_f32(0.0)])
            self.if_then(neg, lambda: self.kill())
        self.if_then(cond, do_clip)

    def apply_alpha_test(self, alpha_f):
        cond = self.has_perm(RBPF_HAS_ALPHAFUNC)
        def do_alpha():
            acp = self.ubo_vec4(51)
            afx = self.extract(self.t_float, acp, 0)
            afy = self.extract(self.t_float, acp, 1)
            af = self.emit_op(self.t_int, 110, [self.emit_op(self.t_float, 129, [afx, self.const_f32(0.5)])])
            c_gt0 = self.emit_op(self.t_bool, 170, [af, self.const_i32(1)])
            c_lt128 = self.emit_op(self.t_bool, 170, [af, self.const_i32(2)])
            c_ge128 = self.emit_op(self.t_bool, 170, [af, self.const_i32(3)])
            c_d3 = self.emit_op(self.t_bool, 170, [af, self.const_i32(4)])

            k1 = self.emit_op(self.t_bool, 167, [c_gt0, self.emit_op(self.t_bool, 188, [alpha_f, self.const_f32(0.0)])])
            k2 = self.emit_op(self.t_bool, 167, [c_lt128, self.emit_op(self.t_bool, 190, [alpha_f, self.const_f32(0.5)])])
            k3 = self.emit_op(self.t_bool, 167, [c_ge128, self.emit_op(self.t_bool, 184, [alpha_f, self.const_f32(0.5)])])
            k4 = self.emit_op(self.t_bool, 167, [c_d3, self.emit_op(self.t_bool, 184, [alpha_f, afy])])
            kill_any = self.emit_op(self.t_bool, 166, [
                self.emit_op(self.t_bool, 166, [k1, k2]),
                self.emit_op(self.t_bool, 166, [k3, k4]),
            ])
            self.if_then(kill_any, lambda: self.kill())
        self.if_then(cond, do_alpha)

    def relief_raycast(self, tc_v2, eye_dir3, height_slot):
        # Unrolled 8-step linear + 4-step binary relief raycast matching QioReliefRayCast
        rx = self.extract(self.t_float, eye_dir3, 0)
        ry = self.extract(self.t_float, eye_dir3, 1)
        rz = self.extract(self.t_float, eye_dir3, 2)
        abs_rz = self.ext(self.t_float, GLSL_FABS, [rz])
        small = self.emit_op(self.t_bool, 184, [abs_rz, self.const_f32(0.001)])
        safe_rz = self.emit_op(self.t_float, 169, [small, self.const_f32(0.001), rz])
        scale = self.emit_op(self.t_float, 136, [self.const_f32(-0.05), safe_rz])
        delta = self.construct(self.t_vec2, [
            self.emit_op(self.t_float, 133, [rx, scale]),
            self.emit_op(self.t_float, 133, [ry, scale]),
        ])
        h_var = self.local_var(self.t_float, self.const_f32(1.0))
        th_init = self.extract(self.t_float, self.sample2d_lod0(height_slot, tc_v2), 3)
        th_var = self.local_var(self.t_float, th_init)

        step_val = 0.125
        for i in range(1, 9):
            cur_h = self.load(self.t_float, h_var)
            cur_th = self.load(self.t_float, th_var)
            cond = self.emit_op(self.t_bool, 188, [cur_th, cur_h])
            next_h = self.const_f32(1.0 - step_val * i)
            def step_body(nh=next_h):
                self.store(h_var, nh)
                uv = self.emit_op(self.t_vec2, 131, [tc_v2, self.emit_op(self.t_vec2, 142, [delta, nh])])
                s_a = self.extract(self.t_float, self.sample2d_lod0(height_slot, uv), 3)
                self.store(th_var, s_a)
            self.if_then(cond, step_body)

        self.store(h_var, self.emit_op(self.t_float, 129, [self.load(self.t_float, h_var), self.const_f32(step_val)]))
        bstep = step_val
        for _ in range(4):
            bstep *= 0.5
            bs_c = self.const_f32(bstep)
            h_try = self.emit_op(self.t_float, 131, [self.load(self.t_float, h_var), bs_c])
            uv = self.emit_op(self.t_vec2, 131, [tc_v2, self.emit_op(self.t_vec2, 142, [delta, h_try])])
            s_a = self.extract(self.t_float, self.sample2d_lod0(height_slot, uv), 3)
            ge = self.emit_op(self.t_bool, 190, [s_a, h_try])
            h_keep = self.emit_op(self.t_float, 129, [h_try, bs_c])
            self.store(h_var, self.emit_op(self.t_float, 169, [ge, h_keep, h_try]))

        final_h = self.load(self.t_float, h_var)
        return self.emit_op(self.t_vec2, 131, [tc_v2, self.emit_op(self.t_vec2, 142, [delta, final_h])])

    def finalize(self):
        fn_main = self.alloc_id()
        entry_lbl = self.alloc_id()
        bound = self.next_id

        words = [0x07230203, 0x00010000, 0, bound, 0]
        words.extend(inst(17, [1]))  # OpCapability Shader
        words.extend(inst(11, [self.glsl_ext] + encode_str("GLSL.std.450")))
        words.extend(inst(14, [0, 1]))  # OpMemoryModel Logical GLSL450
        exec_model = 4 if self.is_fragment else 0
        words.extend(inst(15, [exec_model, fn_main] + encode_str("main") + self.interface_vars))
        if self.is_fragment:
            words.extend(inst(16, [fn_main, 7]))  # OriginUpperLeft
        words.extend(self.decorations)
        words.extend(self.types_consts_globals)
        words.extend(inst(54, [self.t_void, fn_main, 0, self.t_fn_void]))
        words.extend(inst(248, [entry_lbl]))
        words.extend(self.fn_local_vars)
        words.extend(self.fn_body)
        if not self.block_terminated:
            words.extend(inst(253, []))  # OpReturn
        words.extend(inst(56, []))  # OpFunctionEnd
        return struct.pack("<" + "I" * len(words), *words)


def add_3d_vs_inputs(b):
    in_pos  = b.add_input(b.t_vec3, 0)
    in_norm = b.add_input(b.t_vec3, 1)
    in_col  = b.add_input(b.t_vec4, 2)
    in_tc   = b.add_input(b.t_vec2, 3)
    in_lc   = b.add_input(b.t_vec2, 4)
    in_tan  = b.add_input(b.t_vec3, 5)
    in_bin  = b.add_input(b.t_vec3, 6)
    return in_pos, in_norm, in_col, in_tc, in_lc, in_tan, in_bin


# 1. showNormalColors
def build_show_normals_vs():
    b = SpirvBuilder(False)
    in_pos, in_norm, *_ = add_3d_vs_inputs(b)
    out_pos = b.add_output(b.t_vec4, builtin=BUILTIN_POSITION)
    out_norm = b.add_output(b.t_vec3, location=0)

    pos = b.load(b.t_vec3, in_pos)
    norm = b.load(b.t_vec3, in_norm)
    lp = b.vec4_from_vec3_w(pos, b.const_f32(1.0))
    b.store(out_pos, b.mul_mat4_vec4(0, lp))
    b.store(out_norm, norm)
    return b.finalize()


def build_show_normals_fs():
    b = SpirvBuilder(True)
    in_norm = b.add_input(b.t_vec3, 0)
    out_col = b.add_output(b.t_vec4, location=0)

    n = b.safe_normalize3(b.load(b.t_vec3, in_norm))
    n05 = b.emit_op(b.t_vec3, 142, [n, b.const_f32(0.5)])
    rgb = b.emit_op(b.t_vec3, 129, [n05, b.const_vec3(0.5, 0.5, 0.5)])
    b.store(out_col, b.vec4_from_vec3_w(rgb, b.const_f32(1.0)))
    return b.finalize()


# 2. depthPass
def build_depth_pass_vs():
    b = SpirvBuilder(False)
    in_pos, _, _, in_tc, *_ = add_3d_vs_inputs(b)
    out_pos = b.add_output(b.t_vec4, builtin=BUILTIN_POSITION)
    out_tc = b.add_output(b.t_vec2, location=0)
    out_wpos = b.add_output(b.t_vec3, location=1)
    out_zw = b.add_output(b.t_vec2, location=2)

    pos = b.load(b.t_vec3, in_pos)
    lp = b.vec4_from_vec3_w(pos, b.const_f32(1.0))
    clip_pos = b.mul_mat4_vec4(0, lp)
    b.store(out_pos, clip_pos)
    b.store(out_tc, b.load(b.t_vec2, in_tc))
    b.store(out_wpos, b.xyz(b.mul_mat4_vec4(8, lp)))
    b.store(out_zw, b.zw(clip_pos))
    return b.finalize()


def build_depth_pass_fs():
    b = SpirvBuilder(True)
    in_tc = b.add_input(b.t_vec2, 0)
    in_wpos = b.add_input(b.t_vec3, 1)
    in_zw = b.add_input(b.t_vec2, 2)
    out_col = b.add_output(b.t_vec4, location=0)

    b.apply_clip_plane(b.load(b.t_vec3, in_wpos))
    has_a = b.has_perm(RBPF_HAS_ALPHAFUNC)
    def alpha_blk():
        c = b.sample2d(0, b.load(b.t_vec2, in_tc))
        b.apply_alpha_test(b.extract(b.t_float, c, 3))
    b.if_then(has_a, alpha_blk)

    zw = b.load(b.t_vec2, in_zw)
    z = b.extract(b.t_float, zw, 0)
    w = b.extract(b.t_float, zw, 1)
    nz = b.emit_op(b.t_bool, 183, [w, b.const_f32(0.0)])
    div = b.emit_op(b.t_float, 136, [z, b.emit_op(b.t_float, 169, [nz, w, b.const_f32(1.0)])])
    d = b.emit_op(b.t_float, 169, [nz, div, b.const_f32(0.0)])
    dvec = b.construct(b.t_vec4, [d, d, d, b.const_f32(1.0)])
    mcol = b.ubo_vec4(45)
    ma = b.extract(b.t_float, mcol, 3)
    inv_ma = b.emit_op(b.t_float, 131, [b.const_f32(1.0), ma])
    p1 = b.emit_op(b.t_vec4, 142, [dvec, ma])
    p2 = b.emit_op(b.t_vec4, 142, [mcol, inv_ma])
    b.store(out_col, b.emit_op(b.t_vec4, 129, [p1, p2]))
    return b.finalize()


# 3. shader2D (UI + Gaussian Blur + Bloom)
def build_shader2d_vs():
    b = SpirvBuilder(False)
    in_pos = b.add_input(b.t_vec3, 0)
    in_tc = b.add_input(b.t_vec2, 1)
    out_pos = b.add_output(b.t_vec4, builtin=BUILTIN_POSITION)
    out_tc = b.add_output(b.t_vec2, location=0)

    p = b.load(b.t_vec3, in_pos)
    px = b.extract(b.t_float, p, 0)
    py = b.extract(b.t_float, p, 1)
    lp = b.construct(b.t_vec4, [px, py, b.const_f32(0.0), b.const_f32(1.0)])
    b.store(out_pos, b.mul_mat4_vec4(0, lp))
    b.store(out_tc, b.transform_tc(b.load(b.t_vec2, in_tc)))
    return b.finalize()


def build_shader2d_fs():
    b = SpirvBuilder(True)
    in_tc = b.add_input(b.t_vec2, 0)
    out_col = b.add_output(b.t_vec4, location=0)

    uv = b.load(b.t_vec2, in_tc)
    post_mode = b.ubo_perm_comp(3)
    res_var = b.local_var(b.t_vec4, b.const_vec4(0.0, 0.0, 0.0, 1.0))

    is_blur_h = b.emit_op(b.t_bool, 170, [post_mode, b.const_u32(1)])
    is_blur_v = b.emit_op(b.t_bool, 170, [post_mode, b.const_u32(2)])
    is_blur = b.emit_op(b.t_bool, 166, [is_blur_h, is_blur_v])
    is_bloom = b.emit_op(b.t_bool, 170, [post_mode, b.const_u32(3)])

    weights = [0.15957691, 0.14730806, 0.11587662, 0.07767442, 0.04436833, 0.02159639, 0.00895781, 0.00442991]

    def do_blur():
        bscale = b.ext(b.t_float, GLSL_FMAX, [b.extract(b.t_float, b.ubo_vec4(51), 2), b.const_f32(0.01)])
        step_s = b.emit_op(self_t := b.t_float, 133, [b.const_f32(0.002), bscale])
        zero = b.const_f32(0.0)
        sx = b.emit_op(self_t, 169, [is_blur_h, step_s, zero])
        sy = b.emit_op(self_t, 169, [is_blur_h, zero, step_s])
        step_dir = b.construct(b.t_vec2, [sx, sy])
        acc = b.emit_op(b.t_vec4, 142, [b.sample2d(0, uv), b.const_f32(weights[0])])
        for i in range(1, 8):
            ofs = b.emit_op(b.t_vec2, 142, [step_dir, b.const_f32(float(i))])
            s1 = b.sample2d(0, b.emit_op(b.t_vec2, 129, [uv, ofs]))
            s2 = b.sample2d(0, b.emit_op(b.t_vec2, 131, [uv, ofs]))
            pair = b.emit_op(b.t_vec4, 142, [b.emit_op(b.t_vec4, 129, [s1, s2]), b.const_f32(weights[i])])
            acc = b.emit_op(b.t_vec4, 129, [acc, pair])
        b.store(res_var, acc)

    def do_not_blur():
        def do_bloom():
            col = b.sample2d(0, uv)
            qcol = b.sample2d(1, uv)
            rgb = b.xyz(col)
            lum = b.emit_op(b.t_float, 133, [
                b.emit_op(b.t_float, 148, [b.const_vec3(0.2125, 0.7154, 0.0721), rgb]),
                b.const_f32(0.25),
            ])
            avg_lum = b.ext(b.t_float, GLSL_FMAX, [b.extract(b.t_float, b.ubo_vec4(51), 3), b.const_f32(0.05)])
            bright = b.emit_op(b.t_bool, 186, [lum, avg_lum])
            exp_f = b.emit_op(b.t_float, 136, [b.const_f32(-0.5), avg_lum])
            ex_rgb = b.ext(b.t_vec3, GLSL_EXP2, [b.emit_op(b.t_vec3, 142, [rgb, exp_f])])
            one_minus = b.emit_op(b.t_vec3, 131, [b.const_vec3(1.0, 1.0, 1.0), ex_rgb])
            q_add = b.emit_op(b.t_vec3, 142, [b.xyz(qcol), b.const_f32(0.25)])
            toned = b.vec4_from_vec3_w(b.emit_op(b.t_vec3, 129, [one_minus, q_add]), b.const_f32(1.0))
            b.store(res_var, b.emit_op(b.t_vec4, 169, [bright, toned, col]))

        def do_regular_2d():
            col = b.sample2d(0, uv)
            b.apply_alpha_test(b.extract(b.t_float, col, 3))
            has_mc = b.has_perm(RBPF_HAS_MATERIAL_COLOR)
            mc_col = b.emit_op(b.t_vec4, 133, [col, b.ubo_vec4(45)])
            b.store(res_var, b.emit_op(b.t_vec4, 169, [has_mc, mc_col, col]))

        b.if_else(is_bloom, do_bloom, do_regular_2d)

    b.if_else(is_blur, do_blur, do_not_blur)
    b.store(out_col, b.load(b.t_vec4, res_var))
    return b.finalize()


# 4. cubeMapShader
def build_cubemap_vs():
    b = SpirvBuilder(False)
    in_pos, in_norm, *_ = add_3d_vs_inputs(b)
    out_pos = b.add_output(b.t_vec4, builtin=BUILTIN_POSITION)
    out_lpos = b.add_output(b.t_vec3, location=0)
    out_lnorm = b.add_output(b.t_vec3, location=1)
    out_wpos = b.add_output(b.t_vec3, location=2)

    pos = b.load(b.t_vec3, in_pos)
    lp = b.vec4_from_vec3_w(pos, b.const_f32(1.0))
    b.store(out_pos, b.mul_mat4_vec4(0, lp))
    b.store(out_lpos, pos)
    b.store(out_lnorm, b.load(b.t_vec3, in_norm))
    b.store(out_wpos, b.xyz(b.mul_mat4_vec4(8, lp)))
    return b.finalize()


def build_cubemap_fs():
    b = SpirvBuilder(True)
    in_lpos = b.add_input(b.t_vec3, 0)
    in_lnorm = b.add_input(b.t_vec3, 1)
    in_wpos = b.add_input(b.t_vec3, 2)
    out_col = b.add_output(b.t_vec4, location=0)

    wpos = b.load(b.t_vec3, in_wpos)
    b.apply_clip_plane(wpos)
    vorig = b.xyz(b.ubo_vec4(44))
    abs_viewer = b.xyz(b.mul_mat4_vec4(8, b.vec4_from_vec3_w(vorig, b.const_f32(1.0))))
    eye_ray = b.safe_normalize3(b.emit_op(b.t_vec3, 131, [wpos, abs_viewer]))
    wnorm = b.safe_normalize3(b.mul_mat3_vec3(12, b.load(b.t_vec3, in_lnorm)))
    refl_dir = b.ext(b.t_vec3, GLSL_REFLECT, [eye_ray, wnorm])

    cm_mode = b.ubo_perm_comp(2)
    is_refl = b.emit_op(b.t_bool, 171, [cm_mode, b.const_u32(0)])
    dir_var = b.local_var(b.t_vec3, eye_ray)
    b.if_then(is_refl, lambda: b.store(dir_var, refl_dir))

    col = b.sample_cube(6, b.load(b.t_vec3, dir_var))
    has_mc = b.has_perm(RBPF_HAS_MATERIAL_COLOR)
    mc_col = b.emit_op(b.t_vec4, 133, [col, b.ubo_vec4(45)])
    b.store(out_col, b.emit_op(b.t_vec4, 169, [has_mc, mc_col, col]))
    return b.finalize()


# 5. blendMap (4-channel terrain splatting)
def build_blendmap_vs():
    b = SpirvBuilder(False)
    in_pos, _, _, in_tc, *_ = add_3d_vs_inputs(b)
    out_pos = b.add_output(b.t_vec4, builtin=BUILTIN_POSITION)
    out_tc = b.add_output(b.t_vec2, location=0)
    out_lpos = b.add_output(b.t_vec3, location=1)
    out_wpos = b.add_output(b.t_vec3, location=2)

    pos = b.load(b.t_vec3, in_pos)
    lp = b.vec4_from_vec3_w(pos, b.const_f32(1.0))
    b.store(out_pos, b.mul_mat4_vec4(0, lp))
    b.store(out_tc, b.transform_tc(b.load(b.t_vec2, in_tc)))
    b.store(out_lpos, pos)
    b.store(out_wpos, b.xyz(b.mul_mat4_vec4(8, lp)))
    return b.finalize()


def build_blendmap_fs():
    b = SpirvBuilder(True)
    in_tc = b.add_input(b.t_vec2, 0)
    in_lpos = b.add_input(b.t_vec3, 1)
    in_wpos = b.add_input(b.t_vec3, 2)
    out_col = b.add_output(b.t_vec4, location=0)

    b.apply_clip_plane(b.load(b.t_vec3, in_wpos))
    tc = b.load(b.t_vec2, in_tc)
    cr = b.sample2d(1, tc)
    cg = b.sample2d(2, tc)
    cb = b.sample2d(3, tc)

    buv_var = b.local_var(b.t_vec2, tc)
    has_box = b.has_perm(RBPF_HAS_BLEND_BOX)
    def box_blk():
        bmins = b.xyz(b.ubo_vec4(53))
        bmaxs = b.xyz(b.ubo_vec4(54))
        sz = b.ext(b.t_vec3, GLSL_FMAX, [b.emit_op(b.t_vec3, 131, [bmaxs, bmins]), b.const_vec3(0.001, 0.001, 0.001)])
        loc = b.emit_op(b.t_vec3, 131, [b.load(b.t_vec3, in_lpos), bmins])
        u = b.emit_op(b.t_float, 136, [b.extract(b.t_float, loc, 0), b.extract(b.t_float, sz, 0)])
        v = b.emit_op(b.t_float, 136, [b.extract(b.t_float, loc, 1), b.extract(b.t_float, sz, 1)])
        b.store(buv_var, b.construct(b.t_vec2, [u, v]))
        oob1 = b.emit_op(b.t_bool, 166, [
            b.emit_op(b.t_bool, 184, [u, b.const_f32(0.0)]),
            b.emit_op(b.t_bool, 184, [v, b.const_f32(0.0)]),
        ])
        oob2 = b.emit_op(b.t_bool, 166, [
            b.emit_op(b.t_bool, 186, [u, b.const_f32(1.0)]),
            b.emit_op(b.t_bool, 186, [v, b.const_f32(1.0)]),
        ])
        b.if_then(b.emit_op(b.t_bool, 166, [oob1, oob2]), lambda: b.kill())
    b.if_then(has_box, box_blk)

    bl = b.sample2d(0, b.load(b.t_vec2, buv_var))
    pr = b.emit_op(b.t_vec4, 142, [cr, b.extract(b.t_float, bl, 0)])
    pg = b.emit_op(b.t_vec4, 142, [cg, b.extract(b.t_float, bl, 1)])
    pb = b.emit_op(b.t_vec4, 142, [cb, b.extract(b.t_float, bl, 2)])
    b.store(out_col, b.emit_op(b.t_vec4, 129, [b.emit_op(b.t_vec4, 129, [pr, pg]), pb]))
    return b.finalize()


# 6. genericShader (Full multi-stage 3D material shader: lightmap, bump+deluxe, height/relief, sun + 3-cascade shadow map)
def build_generic_vs():
    b = SpirvBuilder(False)
    in_pos, in_norm, in_col, in_tc, in_lc, in_tan, in_bin = add_3d_vs_inputs(b)
    out_pos   = b.add_output(b.t_vec4, builtin=BUILTIN_POSITION)
    out_tc    = b.add_output(b.t_vec2, location=0)
    out_lc    = b.add_output(b.t_vec2, location=1)
    out_col   = b.add_output(b.t_vec4, location=2)
    out_lnorm = b.add_output(b.t_vec3, location=3)
    out_wpos  = b.add_output(b.t_vec3, location=4)
    out_eye   = b.add_output(b.t_vec3, location=5)
    out_tan   = b.add_output(b.t_vec3, location=6)
    out_bin   = b.add_output(b.t_vec3, location=7)
    out_lpos  = b.add_output(b.t_vec3, location=8)

    pos  = b.load(b.t_vec3, in_pos)
    norm = b.load(b.t_vec3, in_norm)
    col  = b.load(b.t_vec4, in_col)
    tc   = b.load(b.t_vec2, in_tc)
    lc   = b.load(b.t_vec2, in_lc)
    tan  = b.load(b.t_vec3, in_tan)
    binv = b.load(b.t_vec3, in_bin)

    lp = b.vec4_from_vec3_w(pos, b.const_f32(1.0))
    b.store(out_pos, b.mul_mat4_vec4(0, lp))
    b.store(out_wpos, b.xyz(b.mul_mat4_vec4(8, lp)))
    b.store(out_lpos, pos)

    tc_var = b.local_var(b.t_vec2, tc)
    b.if_then(b.has_perm(RBPF_HAS_TEXGEN_ENV), lambda: b.store(tc_var, b.calc_env_tc(pos, norm)))
    b.store(out_tc, b.transform_tc(b.load(b.t_vec2, tc_var)))
    b.store(out_lc, lc)
    b.store(out_col, col)
    b.store(out_lnorm, norm)
    b.store(out_tan, tan)
    b.store(out_bin, binv)

    dir_eye = b.emit_op(b.t_vec3, 131, [b.xyz(b.ubo_vec4(44)), pos])
    tbn_eye = b.construct(b.t_vec3, [
        b.emit_op(b.t_float, 148, [tan, dir_eye]),
        b.emit_op(b.t_float, 148, [binv, dir_eye]),
        b.emit_op(b.t_float, 148, [norm, dir_eye]),
    ])
    b.store(out_eye, tbn_eye)
    return b.finalize()


def emit_inside_aabb(b, p3, mins3, maxs3):
    conds = []
    for axis in range(3):
        pv = b.extract(b.t_float, p3, axis)
        mn = b.extract(b.t_float, mins3, axis)
        mx = b.extract(b.t_float, maxs3, axis)
        conds.append(b.emit_op(b.t_bool, 186, [pv, mn]))
        conds.append(b.emit_op(b.t_bool, 184, [pv, mx]))
    res = conds[0]
    for c in conds[1:]:
        res = b.emit_op(b.t_bool, 167, [res, c])
    return res


def emit_sample_shadow_slot(b, slot_int_id, first_slot, count, uv):
    d = b.sample_shadow_r(first_slot, uv)
    for idx in range(1, count):
        is_i = b.emit_op(b.t_bool, 170, [slot_int_id, b.const_i32(idx)])
        di = b.sample_shadow_r(first_slot + idx, uv)
        d = b.emit_op(b.t_float, 169, [is_i, di, d])
    return d


def build_generic_fs():
    b = SpirvBuilder(True)
    in_tc    = b.add_input(b.t_vec2, 0)
    in_lc    = b.add_input(b.t_vec2, 1)
    in_col   = b.add_input(b.t_vec4, 2)
    in_lnorm = b.add_input(b.t_vec3, 3)
    in_wpos  = b.add_input(b.t_vec3, 4)
    in_eye   = b.add_input(b.t_vec3, 5)
    in_tan   = b.add_input(b.t_vec3, 6)
    in_bin   = b.add_input(b.t_vec3, 7)
    in_lpos  = b.add_input(b.t_vec3, 8)
    out_col  = b.add_output(b.t_vec4, location=0)

    wpos = b.load(b.t_vec3, in_wpos)
    b.apply_clip_plane(wpos)

    lc = b.load(b.t_vec2, in_lc)
    out_var = b.local_var(b.t_vec4, b.const_vec4(1.0, 1.0, 1.0, 1.0))

    def do_only_lm():
        lm_c = b.sample2d(0, lc)
        mc = b.emit_op(b.t_vec4, 133, [lm_c, b.ubo_vec4(45)])
        b.store(out_var, b.emit_op(b.t_vec4, 169, [b.has_perm(RBPF_HAS_MATERIAL_COLOR), mc, lm_c]))

    def do_full_generic():
        tc_var = b.local_var(b.t_vec2, b.load(b.t_vec2, in_tc))
        def do_height():
            eye_dir = b.safe_normalize3(b.load(b.t_vec3, in_eye))
            relief_on = b.emit_op(b.t_bool, 172, [b.ubo_perm_comp(1), b.const_u32(0)])
            def do_relief():
                b.store(tc_var, b.relief_raycast(b.load(b.t_vec2, tc_var), eye_dir, 3))
            def do_parallax():
                cur = b.load(b.t_vec2, tc_var)
                hs = b.sample2d(3, cur)
                ofs = b.emit_op(b.t_vec2, 131, [
                    b.emit_op(b.t_vec2, 142, [b.xy(hs), b.const_f32(0.05)]),
                    b.const_vec2(0.02, 0.02),
                ])
                b.store(tc_var, b.emit_op(b.t_vec2, 129, [b.emit_op(b.t_vec2, 133, [ofs, b.xy(eye_dir)]), cur]))
            b.if_else(relief_on, do_relief, do_parallax)
        b.if_then(b.has_perm(RBPF_HAS_HEIGHT_MAP), do_height)

        tc = b.load(b.t_vec2, tc_var)
        base_col = b.sample2d(0, tc)
        b.apply_alpha_test(b.extract(b.t_float, base_col, 3))

        lnorm = b.load(b.t_vec3, in_lnorm)
        tan = b.load(b.t_vec3, in_tan)
        binv = b.load(b.t_vec3, in_bin)

        has_lm = b.has_perm(RBPF_HAS_LIGHTMAP)
        has_dlx_bump = b.emit_op(b.t_bool, 167, [
            has_lm,
            b.emit_op(b.t_bool, 167, [b.has_perm(RBPF_HAS_BUMP_MAP), b.has_perm(RBPF_HAS_DELUXEMAP)]),
        ])

        def do_deluxe_bump():
            dlx = b.emit_op(b.t_vec3, 142, [
                b.emit_op(b.t_vec3, 131, [b.xyz(b.sample2d(4, lc)), b.const_vec3(0.5, 0.5, 0.5)]),
                b.const_f32(-2.0),
            ])
            bn = b.emit_op(b.t_vec3, 142, [
                b.emit_op(b.t_vec3, 131, [b.xyz(b.sample2d(2, tc)), b.const_vec3(0.5, 0.5, 0.5)]),
                b.const_f32(2.0),
            ])
            t0 = b.emit_op(b.t_vec3, 142, [tan, b.extract(b.t_float, bn, 0)])
            t1 = b.emit_op(b.t_vec3, 142, [binv, b.extract(b.t_float, bn, 1)])
            t2 = b.emit_op(b.t_vec3, 142, [lnorm, b.extract(b.t_float, bn, 2)])
            wn = b.emit_op(b.t_vec3, 127, [b.emit_op(b.t_vec3, 129, [b.emit_op(b.t_vec3, 129, [t0, t1]), t2])])
            af = b.ext(b.t_float, GLSL_FMAX, [
                b.emit_op(b.t_float, 148, [b.safe_normalize3(wn), b.safe_normalize3(dlx)]),
                b.const_f32(0.0),
            ])
            lit = b.emit_op(b.t_vec4, 142, [b.emit_op(b.t_vec4, 133, [base_col, b.sample2d(1, lc)]), af])
            mc_lit = b.emit_op(b.t_vec4, 133, [lit, b.ubo_vec4(45)])
            b.store(out_var, b.emit_op(b.t_vec4, 169, [b.has_perm(RBPF_HAS_MATERIAL_COLOR), mc_lit, lit]))

        def do_standard_stage():
            c_var = b.local_var(b.t_vec4, base_col)
            b.if_then(has_lm, lambda: b.store(c_var, b.emit_op(b.t_vec4, 133, [b.load(b.t_vec4, c_var), b.sample2d(1, lc)])))
            b.if_then(b.has_perm(RBPF_HAS_VERTEX_COLORS), lambda: b.store(c_var, b.emit_op(b.t_vec4, 133, [b.load(b.t_vec4, c_var), b.load(b.t_vec4, in_col)])))
            b.if_then(b.has_perm(RBPF_HAS_MATERIAL_COLOR), lambda: b.store(c_var, b.emit_op(b.t_vec4, 133, [b.load(b.t_vec4, c_var), b.ubo_vec4(45)])))

            def do_sun():
                cur_c = b.load(b.t_vec4, c_var)
                sun_v = b.ubo_vec4(46)
                sun_dir = b.safe_normalize3(b.xyz(sun_v))
                min_sh = b.extract(b.t_float, sun_v, 3)
                af = b.emit_op(b.t_float, 148, [b.safe_normalize3(lnorm), sun_dir])
                neg = b.emit_op(b.t_bool, 184, [af, b.const_f32(0.0)])
                def sun_backface():
                    ms_col = b.emit_op(b.t_vec4, 142, [cur_c, min_sh])
                    b.store(c_var, b.emit_op(b.t_vec4, 169, [b.has_perm(RBPF_HAS_MIN_SHADOW), ms_col, b.const_vec4(0.0, 0.0, 0.0, 0.0)]))
                def sun_frontface():
                    rgb = b.emit_op(b.t_vec3, 142, [b.xyz(cur_c), af])
                    b.store(c_var, b.vec4_from_vec3_w(rgb, b.extract(b.t_float, cur_c, 3)))
                    def do_dsm():
                        split_var = b.local_var(b.t_int, b.const_i32(0))
                        def pick_lod():
                            in0 = emit_inside_aabb(b, wpos, b.xyz(b.ubo_vec4(55)), b.xyz(b.ubo_vec4(56)))
                            in1 = emit_inside_aabb(b, wpos, b.xyz(b.ubo_vec4(57)), b.xyz(b.ubo_vec4(58)))
                            not_in1 = b.emit_op(b.t_bool, 168, [in1])
                            use2 = b.emit_op(b.t_bool, 167, [b.has_perm(RBPF_HAS_SHADOW_LOD2), not_in1])
                            s12 = b.emit_op(b.t_int, 169, [use2, b.const_i32(2), b.const_i32(1)])
                            b.store(split_var, b.emit_op(b.t_int, 169, [in0, b.const_i32(0), s12]))
                        b.if_then(b.has_perm(RBPF_HAS_SHADOW_LOD1), pick_lod)

                        sp = b.load(b.t_int, split_var)
                        lp4 = b.vec4_from_vec3_w(b.load(b.t_vec3, in_lpos), b.const_f32(1.0))
                        sc0 = b.mul_mat4_vec4(20, lp4)
                        sc1 = b.mul_mat4_vec4(24, lp4)
                        sc2 = b.mul_mat4_vec4(28, lp4)
                        sc01 = b.emit_op(b.t_vec4, 169, [b.emit_op(b.t_bool, 170, [sp, b.const_i32(1)]), sc1, sc0])
                        sc = b.emit_op(b.t_vec4, 169, [b.emit_op(b.t_bool, 170, [sp, b.const_i32(2)]), sc2, sc01])

                        sc_w = b.extract(b.t_float, sc, 3)
                        pos_w = b.emit_op(b.t_bool, 186, [sc_w, b.const_f32(0.0)])
                        safe_w = b.emit_op(b.t_float, 169, [pos_w, sc_w, b.const_f32(1.0)])
                        proj = b.emit_op(b.t_vec3, 142, [b.xyz(sc), b.emit_op(b.t_float, 136, [b.const_f32(1.0), safe_w])])
                        in_uv = emit_inside_aabb(b, proj, b.const_vec3(0.0, 0.0, 0.0), b.const_vec3(1.0, 1.0, 1.0))
                        d = emit_sample_shadow_slot(b, sp, 7, 3, b.xy(proj))
                        pz = b.emit_op(b.t_float, 131, [b.extract(b.t_float, proj, 2), b.const_f32(0.0015)])
                        lit_b = b.emit_op(b.t_bool, 188, [pz, d])
                        sh_raw = b.emit_op(b.t_float, 169, [lit_b, b.const_f32(1.0), b.const_f32(0.0)])
                        valid = b.emit_op(b.t_bool, 167, [pos_w, in_uv])
                        sh = b.emit_op(b.t_float, 169, [valid, sh_raw, b.const_f32(1.0)])
                        sh_min = b.ext(b.t_float, GLSL_FMAX, [sh, min_sh])
                        sh_final = b.emit_op(b.t_float, 169, [b.has_perm(RBPF_HAS_MIN_SHADOW), sh_min, sh])

                        cur2 = b.load(b.t_vec4, c_var)
                        b.store(c_var, b.vec4_from_vec3_w(b.emit_op(b.t_vec3, 142, [b.xyz(cur2), sh_final]), b.extract(b.t_float, cur2, 3)))
                    b.if_then(b.has_perm(RBPF_HAS_DIR_SHADOW_MAP), do_dsm)
                b.if_else(neg, sun_backface, sun_frontface)
            b.if_then(b.has_perm(RBPF_HAS_SUNLIGHT), do_sun)
            b.store(out_var, b.load(b.t_vec4, c_var))

        b.if_else(has_dlx_bump, do_deluxe_bump, do_standard_stage)

    b.if_else(b.has_perm(RBPF_ONLY_LIGHTMAP), do_only_lm, do_full_generic)
    b.store(out_col, b.load(b.t_vec4, out_var))
    return b.finalize()


# 7. perPixelLighting (Dynamic point & spot lights with bump, height/relief, specular, spot & 6-face point shadow maps)
def build_lighting_vs():
    b = SpirvBuilder(False)
    in_pos, in_norm, _, in_tc, _, in_tan, in_bin = add_3d_vs_inputs(b)
    out_pos   = b.add_output(b.t_vec4, builtin=BUILTIN_POSITION)
    out_tc    = b.add_output(b.t_vec2, location=0)
    out_lpos  = b.add_output(b.t_vec3, location=1)
    out_lnorm = b.add_output(b.t_vec3, location=2)
    out_wpos  = b.add_output(b.t_vec3, location=3)
    out_eye   = b.add_output(b.t_vec3, location=4)
    out_tan   = b.add_output(b.t_vec3, location=5)
    out_bin   = b.add_output(b.t_vec3, location=6)

    pos  = b.load(b.t_vec3, in_pos)
    norm = b.load(b.t_vec3, in_norm)
    tc   = b.load(b.t_vec2, in_tc)
    tan  = b.load(b.t_vec3, in_tan)
    binv = b.load(b.t_vec3, in_bin)

    lp = b.vec4_from_vec3_w(pos, b.const_f32(1.0))
    b.store(out_pos, b.mul_mat4_vec4(0, lp))
    b.store(out_wpos, b.xyz(b.mul_mat4_vec4(8, lp)))
    b.store(out_tc, b.transform_tc(tc))
    b.store(out_lpos, pos)
    b.store(out_lnorm, norm)
    b.store(out_tan, tan)
    b.store(out_bin, binv)

    dir_eye = b.emit_op(b.t_vec3, 131, [b.xyz(b.ubo_vec4(44)), pos])
    b.store(out_eye, b.construct(b.t_vec3, [
        b.emit_op(b.t_float, 148, [tan, dir_eye]),
        b.emit_op(b.t_float, 148, [binv, dir_eye]),
        b.emit_op(b.t_float, 148, [norm, dir_eye]),
    ]))
    return b.finalize()


def build_lighting_fs():
    b = SpirvBuilder(True)
    in_tc    = b.add_input(b.t_vec2, 0)
    in_lpos  = b.add_input(b.t_vec3, 1)
    in_lnorm = b.add_input(b.t_vec3, 2)
    in_wpos  = b.add_input(b.t_vec3, 3)
    in_eye   = b.add_input(b.t_vec3, 4)
    in_tan   = b.add_input(b.t_vec3, 5)
    in_bin   = b.add_input(b.t_vec3, 6)
    out_col  = b.add_output(b.t_vec4, location=0)

    wpos = b.load(b.t_vec3, in_wpos)
    b.apply_clip_plane(wpos)
    lpos = b.load(b.t_vec3, in_lpos)
    lnorm = b.load(b.t_vec3, in_lnorm)
    tan = b.load(b.t_vec3, in_tan)
    binv = b.load(b.t_vec3, in_bin)

    out_var = b.local_var(b.t_vec4, b.const_vec4(0.0, 0.0, 0.0, 0.0))

    lor = b.ubo_vec4(48)
    l_orig = b.xyz(lor)
    radius = b.extract(b.t_float, lor, 3)
    l2v = b.emit_op(b.t_vec3, 131, [l_orig, lpos])
    dist = b.ext(b.t_float, GLSL_LENGTH, [l2v])

    in_range = b.emit_op(b.t_bool, 167, [
        b.emit_op(b.t_bool, 186, [radius, b.const_f32(0.0)]),
        b.emit_op(b.t_bool, 188, [dist, radius]),
    ])

    def do_in_range():
        tc_var = b.local_var(b.t_vec2, b.load(b.t_vec2, in_tc))
        has_bh = b.has_perm(RBPF_HAS_BUMP_HEIGHT_MAP)
        has_any_h = b.emit_op(b.t_bool, 166, [b.has_perm(RBPF_HAS_HEIGHT_MAP), has_bh])
        def do_h():
            eye_dir = b.safe_normalize3(b.load(b.t_vec3, in_eye))
            relief_on = b.emit_op(b.t_bool, 172, [b.ubo_perm_comp(1), b.const_u32(0)])
            def do_relief():
                def r_bump():
                    b.store(tc_var, b.relief_raycast(b.load(b.t_vec2, tc_var), eye_dir, 2))
                def r_hmap():
                    b.store(tc_var, b.relief_raycast(b.load(b.t_vec2, tc_var), eye_dir, 3))
                b.if_else(has_bh, r_bump, r_hmap)
            def do_par():
                cur = b.load(b.t_vec2, tc_var)
                hs = b.emit_op(b.t_vec4, 169, [has_bh, b.sample2d(2, cur), b.sample2d(3, cur)])
                ofs = b.emit_op(b.t_vec2, 131, [
                    b.emit_op(b.t_vec2, 142, [b.xy(hs), b.const_f32(0.05)]),
                    b.const_vec2(0.02, 0.02),
                ])
                b.store(tc_var, b.emit_op(b.t_vec2, 129, [b.emit_op(b.t_vec2, 133, [ofs, b.xy(eye_dir)]), cur]))
            b.if_else(relief_on, do_relief, do_par)
        b.if_then(has_any_h, do_h)

        tc = b.load(b.t_vec2, tc_var)
        tex_col = b.sample2d(0, tc)
        b.apply_alpha_test(b.extract(b.t_float, tex_col, 3))

        inv_d = b.emit_op(b.t_float, 136, [b.const_f32(1.0), b.ext(b.t_float, GLSL_FMAX, [dist, b.const_f32(0.0001)])])
        ldir = b.emit_op(b.t_vec3, 142, [l2v, inv_d])

        spot_v = b.ubo_vec4(49)
        spot_dot = b.emit_op(b.t_float, 148, [ldir, b.xyz(spot_v)])
        neg_sdot = b.emit_op(b.t_float, 127, [spot_dot])
        spot_ok = b.emit_op(b.t_bool, 166, [
            b.emit_op(b.t_bool, 168, [b.has_perm(RBPF_IS_SPOTLIGHT)]),
            b.emit_op(b.t_bool, 190, [neg_sdot, b.extract(b.t_float, spot_v, 3)]),
        ])

        def do_spot_ok():
            n_var = b.local_var(b.t_vec3, b.safe_normalize3(lnorm))
            def do_bump():
                bn = b.emit_op(b.t_vec3, 142, [
                    b.emit_op(b.t_vec3, 131, [b.xyz(b.sample2d(2, tc)), b.const_vec3(0.5, 0.5, 0.5)]),
                    b.const_f32(2.0),
                ])
                t0 = b.emit_op(b.t_vec3, 142, [tan, b.extract(b.t_float, bn, 0)])
                t1 = b.emit_op(b.t_vec3, 142, [binv, b.extract(b.t_float, bn, 1)])
                t2 = b.emit_op(b.t_vec3, 142, [lnorm, b.extract(b.t_float, bn, 2)])
                b.store(n_var, b.safe_normalize3(b.emit_op(b.t_vec3, 129, [b.emit_op(b.t_vec3, 129, [t0, t1]), t2])))
            b.if_then(b.has_perm(RBPF_HAS_BUMP_MAP), do_bump)

            use_n = b.load(b.t_vec3, n_var)
            raw_af = b.emit_op(b.t_float, 148, [use_n, ldir])
            abs_af = b.ext(b.t_float, GLSL_FABS, [raw_af])
            af0 = b.emit_op(b.t_float, 169, [b.has_perm(RBPF_IS_TWO_SIDED), abs_af, raw_af])
            af = b.emit_op(b.t_float, 169, [b.has_perm(RBPF_IGNORE_ANGLE_FACTOR), b.const_f32(1.0), af0])
            pos_af = b.emit_op(b.t_bool, 186, [af, b.const_f32(0.0)])

            def do_lit():
                df0 = b.emit_op(b.t_float, 131, [b.const_f32(1.0), b.emit_op(b.t_float, 136, [dist, radius])])
                df = b.emit_op(b.t_float, 169, [b.has_perm(RBPF_IGNORE_DIST_FACTOR), b.const_f32(1.0), df0])

                sh_var = b.local_var(b.t_float, b.const_f32(1.0))
                has_ssm = b.has_perm(RBPF_SPOT_SHADOW_MAP)
                has_psm = b.has_perm(RBPF_POINT_SHADOW_MAP)
                has_any_sm = b.emit_op(b.t_bool, 166, [has_ssm, has_psm])
                def do_sm():
                    side_var = b.local_var(b.t_int, b.const_i32(0))
                    def pick_cube_side():
                        lw = b.xyz(b.mul_mat4_vec4(8, b.vec4_from_vec3_w(l_orig, b.const_f32(1.0))))
                        v = b.emit_op(b.t_vec3, 131, [lw, wpos])
                        normals = [
                            (1.0, 0.0, 0.0), (-1.0, 0.0, 0.0),
                            (0.0, -1.0, 0.0), (0.0, 1.0, 0.0),
                            (0.0, 0.0, -1.0), (0.0, 0.0, 1.0),
                        ]
                        min_d = b.const_f32(0.0)
                        best = b.const_i32(0)
                        for idx, (nx, ny, nz) in enumerate(normals):
                            dv = b.emit_op(b.t_float, 148, [b.const_vec3(nx, ny, nz), v])
                            lt = b.emit_op(b.t_bool, 184, [dv, min_d])
                            min_d = b.emit_op(b.t_float, 169, [lt, dv, min_d])
                            best = b.emit_op(b.t_int, 169, [lt, b.const_i32(idx), best])
                        b.store(side_var, best)
                    b.if_then(has_psm, pick_cube_side)

                    side = b.load(b.t_int, side_var)
                    lp4 = b.vec4_from_vec3_w(lpos, b.const_f32(1.0))
                    sc = b.mul_mat4_vec4(20, lp4)
                    for idx in range(1, 6):
                        sci = b.mul_mat4_vec4(20 + idx * 4, lp4)
                        sc = b.emit_op(b.t_vec4, 169, [b.emit_op(b.t_bool, 170, [side, b.const_i32(idx)]), sci, sc])

                    sc_w = b.extract(b.t_float, sc, 3)
                    pos_w = b.emit_op(b.t_bool, 186, [sc_w, b.const_f32(0.0)])
                    safe_w = b.emit_op(b.t_float, 169, [pos_w, sc_w, b.const_f32(1.0)])
                    proj = b.emit_op(b.t_vec3, 142, [b.xyz(sc), b.emit_op(b.t_float, 136, [b.const_f32(1.0), safe_w])])
                    d = emit_sample_shadow_slot(b, side, 7, 6, b.xy(proj))
                    pz = b.emit_op(b.t_float, 131, [b.extract(b.t_float, proj, 2), b.const_f32(0.002)])
                    lit_b = b.emit_op(b.t_bool, 188, [pz, d])
                    sh_val = b.emit_op(b.t_float, 169, [lit_b, b.const_f32(1.0), b.const_f32(0.0)])
                    b.store(sh_var, b.emit_op(b.t_float, 169, [pos_w, sh_val, b.const_f32(1.0)]))
                b.if_then(has_any_sm, do_sm)

                atten = b.emit_op(b.t_float, 133, [b.emit_op(b.t_float, 133, [af, df]), b.load(b.t_float, sh_var)])
                base_plus_spec = b.local_var(b.t_vec4, tex_col)
                def do_spec():
                    vvec = b.safe_normalize3(b.emit_op(b.t_vec3, 131, [b.xyz(b.ubo_vec4(44)), lpos]))
                    rvec = b.safe_normalize3(b.emit_op(b.t_vec3, 127, [b.ext(b.t_vec3, GLSL_REFLECT, [ldir, use_n])]))
                    shin = b.extract(b.t_float, b.ubo_vec4(50), 3)
                    rdv = b.ext(b.t_float, GLSL_FMAX, [b.emit_op(b.t_float, 148, [rvec, vvec]), b.const_f32(0.0001)])
                    pw = b.ext(b.t_float, GLSL_POW, [rdv, b.ext(b.t_float, GLSL_FMAX, [shin, b.const_f32(1.0)])])
                    sp_col = b.emit_op(b.t_vec4, 142, [b.sample2d(5, tc), pw])
                    pos_sh = b.emit_op(b.t_bool, 186, [shin, b.const_f32(0.0)])
                    add_s = b.emit_op(b.t_vec4, 129, [tex_col, sp_col])
                    b.store(base_plus_spec, b.emit_op(b.t_vec4, 169, [pos_sh, add_s, tex_col]))
                b.if_then(b.has_perm(RBPF_HAS_SPECULAR_MAP), do_spec)

                fc = b.emit_op(b.t_vec4, 142, [b.load(b.t_vec4, base_plus_spec), atten])
                lcol = b.xyz(b.ubo_vec4(50))
                fc_lc = b.vec4_from_vec3_w(b.emit_op(b.t_vec3, 133, [b.xyz(fc), lcol]), b.extract(b.t_float, fc, 3))
                b.store(out_var, b.emit_op(b.t_vec4, 169, [b.has_perm(RBPF_HAS_LIGHT_COLOR), fc_lc, fc]))

            b.if_then(pos_af, do_lit)
        b.if_then(spot_ok, do_spot_ok)

    b.if_then(in_range, do_in_range)
    b.store(out_col, b.load(b.t_vec4, out_var))
    return b.finalize()


def main():
    repo_root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    out_dir = os.path.join(repo_root, "game", "baseqio", "spirv")
    os.makedirs(out_dir, exist_ok=True)

    modules = [
        ("genericShader.vert.spv", build_generic_vs),
        ("genericShader.frag.spv", build_generic_fs),
        ("perPixelLighting.vert.spv", build_lighting_vs),
        ("perPixelLighting.frag.spv", build_lighting_fs),
        ("cubeMapShader.vert.spv", build_cubemap_vs),
        ("cubeMapShader.frag.spv", build_cubemap_fs),
        ("blendMap.vert.spv", build_blendmap_vs),
        ("blendMap.frag.spv", build_blendmap_fs),
        ("shader2D.vert.spv", build_shader2d_vs),
        ("shader2D.frag.spv", build_shader2d_fs),
        ("depthPass.vert.spv", build_depth_pass_vs),
        ("depthPass.frag.spv", build_depth_pass_fs),
        ("showNormalColors.vert.spv", build_show_normals_vs),
        ("showNormalColors.frag.spv", build_show_normals_fs),
    ]

    for fname, builder_fn in modules:
        data = builder_fn()
        full_path = os.path.join(out_dir, fname)
        with open(full_path, "wb") as f:
            f.write(data)
        magic, version, gen, bound, schema = struct.unpack_from("<5I", data, 0)
        assert magic == 0x07230203 and len(data) % 4 == 0
        print(f"Generated {fname:28s} ({len(data):5d} bytes, bound={bound})")


if __name__ == "__main__":
    main()
