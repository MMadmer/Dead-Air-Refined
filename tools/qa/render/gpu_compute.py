#!/usr/bin/env python3
# Copyright (c) 2026 Grizzly
# Released under the MIT licence, see License.txt
"""Runs a compute shader of the game on the graphics card without the game.

The shader is compiled as the engine compiles it (Check-ShaderLinkage.py), its constants and resources are given by the
names they have in the text, and what it wrote comes back as numpy arrays with the time the card took:

    gpu = Gpu()
    volume = gpu.image((32, 128, 128, 4), "f2")
    shader = gpu.shader("da_wind_local")
    ms = shader.run((40, 1, 1), {"da_wl_layout": (24576, 90112, 60, 0)}, {"da_wl_data": gpu.buffer(data), "u_wind0": volume})
    volume.read()

The structures of Vulkan are read from Externals/Vulkan-Headers. Resources are kept in the general layout and every run
waits for its end: this is a bench for checks, not a renderer.
"""
import ctypes
import functools
import importlib.util
import pathlib
import re
import struct
import sys

import numpy as np

ROOT = pathlib.Path(__file__).resolve().parents[3]
HEADERS = ROOT / "Externals" / "Vulkan-Headers" / "include" / "vulkan"

_spec = importlib.util.spec_from_file_location("shader_linkage", ROOT / "tools" / "qa" / "Check-ShaderLinkage.py")
linkage = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(linkage)


class Header:
    """The types and constants of vulkan_core.h, made when they are asked for."""

    PLAIN = {"void": None, "char": ctypes.c_char, "float": ctypes.c_float, "int32_t": ctypes.c_int32,
             "uint32_t": ctypes.c_uint32, "uint64_t": ctypes.c_uint64, "int64_t": ctypes.c_int64, "size_t": ctypes.c_size_t,
             "uint8_t": ctypes.c_uint8, "uint16_t": ctypes.c_uint16, "int": ctypes.c_int}

    def __init__(self, folder):
        self.text = re.sub(r"//[^\n]*|/\*.*?\*/", "", (folder / "vulkan_core.h").read_text("utf-8"), flags=re.S)
        self.constants = {}
        for name, value in re.findall(r"^\s*#define (VK_\w+)\s+\(?(~?\w+)\)?\s*$", self.text, re.M):
            self._constant(name, value)
        for name, value in re.findall(r"^\s*(?:static const \w+ )?(VK_\w+)\s*=\s*(-?\w+)", self.text, re.M):
            self._constant(name, value)

    def _constant(self, name, value):
        known = self.constants.get(value)
        if known is None:
            match = re.fullmatch(r"(~?)(-?(?:0x[0-9a-fA-F]+|\d+))(ULL|U)?", value)
            if not match:
                return
            known = int(match[2], 0)
            if match[1]:
                known = ~known & (2**64 - 1 if match[3] == "ULL" else 2**32 - 1)
        self.constants[name] = known

    def __getattr__(self, name):
        if name.startswith("VK_"):
            return self.constants[name]
        if name.startswith("Vk"):
            return self.type(name)
        raise AttributeError(name)

    @functools.cached_property
    def _tags(self):
        return {name.replace("_", ""): value for name, value in self.constants.items() if name.startswith("VK_STRUCTURE_TYPE_")}

    def tag(self, name):
        """The sType of a structure."""
        return self._tags["VKSTRUCTURETYPE" + name[2:].upper()]

    @functools.cache
    def type(self, name):
        if name in self.PLAIN:
            return self.PLAIN[name]
        alias = re.search(rf"^typedef (\w+) {name};", self.text, re.M)
        if alias:
            return self.type(alias[1])
        if re.search(rf"VK_DEFINE_HANDLE\({name}\)", self.text):
            return ctypes.c_void_p
        if re.search(rf"VK_DEFINE_NON_DISPATCHABLE_HANDLE\({name}\)", self.text):
            return ctypes.c_uint64
        if re.search(rf"typedef enum {name} ", self.text):
            return ctypes.c_int32
        body = re.search(rf"typedef (struct|union) {name} \{{(.*?)\}} {name};", self.text, re.S)
        if not body:
            return ctypes.c_void_p  # a function of the loader's or of the application's
        fields = []
        for line in filter(None, (field.strip() for field in body[2].split(";"))):
            kind, field, size = re.fullmatch(r"(.*?[\s*])(\w+)((?:\[\w+\])*)", line, re.S).groups()
            made = ctypes.c_void_p if "*" in kind else self.type(re.sub(r"const |struct ", "", kind).strip())
            for length in reversed(re.findall(r"\[(\w+)\]", size)):
                made *= int(length) if length.isdigit() else self.constants[length]
            fields.append((field, made))
        base = ctypes.Structure if body[1] == "struct" else ctypes.Union
        return type(name, (base,), {"_fields_": fields})


vk = Header(HEADERS)


def made(name, **values):
    """A structure with its type set, its arrays and nested structures kept alive by it."""
    s = getattr(vk, name)()
    s.kept = values
    if hasattr(s, "sType"):
        s.sType = vk.tag(name)
    for field, value in values.items():
        if isinstance(value, (ctypes.Structure, ctypes.Array)) and dict(s._fields_)[field] is ctypes.c_void_p:
            value = ctypes.addressof(value)
        setattr(s, field, value)
    return s


def listed(items):
    return (type(items[0]) * len(items))(*items)


FORMATS = {
    ("f2", 4): "VK_FORMAT_R16G16B16A16_SFLOAT", ("f2", 2): "VK_FORMAT_R16G16_SFLOAT", ("f2", 1): "VK_FORMAT_R16_SFLOAT",
    ("f4", 4): "VK_FORMAT_R32G32B32A32_SFLOAT", ("f4", 2): "VK_FORMAT_R32G32_SFLOAT", ("f4", 1): "VK_FORMAT_R32_SFLOAT",
    ("u1", 4): "VK_FORMAT_R8G8B8A8_UNORM", ("u1", 1): "VK_FORMAT_R8_UNORM",
}


class Gpu:
    def __init__(self, compiler=None):
        self.dll = ctypes.WinDLL("vulkan-1.dll")
        app = made("VkApplicationInfo", apiVersion=(1 << 22) | (3 << 12))
        self.instance = self.create("vkCreateInstance", ctypes.c_void_p, made("VkInstanceCreateInfo", pApplicationInfo=app))
        count = ctypes.c_uint32()
        self.call("vkEnumeratePhysicalDevices", self.instance, count, None)
        cards = (ctypes.c_void_p * count.value)()
        self.call("vkEnumeratePhysicalDevices", self.instance, count, cards)
        best = None
        for card in map(ctypes.c_void_p, cards):
            about = vk.VkPhysicalDeviceProperties()
            self.call("vkGetPhysicalDeviceProperties", card, about)
            if best is None or about.deviceType == vk.VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
                best = card, about
        self.card, self.about = best
        self.name = self.about.deviceName.decode()

        # Everything the card can do, but for what costs time on every access.
        chain = [made(f"VkPhysicalDeviceVulkan{v}Features") for v in (11, 12, 13)]
        for a, b in zip(chain, chain[1:]):
            a.pNext = ctypes.addressof(b)
        features = made("VkPhysicalDeviceFeatures2", pNext=chain[0])
        self.call("vkGetPhysicalDeviceFeatures2", self.card, features)
        features.features.robustBufferAccess = 0
        priority = (ctypes.c_float * 1)(1.0)
        queue = made("VkDeviceQueueCreateInfo", queueFamilyIndex=0, queueCount=1, pQueuePriorities=priority)
        self.device = self.create("vkCreateDevice", ctypes.c_void_p, made("VkDeviceCreateInfo", pNext=features,
            queueCreateInfoCount=1, pQueueCreateInfos=queue), self.card)
        self.queue = ctypes.c_void_p()
        self.call("vkGetDeviceQueue", self.device, 0, 0, self.queue)
        self.memories = vk.VkPhysicalDeviceMemoryProperties()
        self.call("vkGetPhysicalDeviceMemoryProperties", self.card, self.memories)

        pool = self.create("vkCreateCommandPool", ctypes.c_uint64, made("VkCommandPoolCreateInfo",
            flags=vk.VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, queueFamilyIndex=0))
        self.commands = ctypes.c_void_p()
        self.call("vkAllocateCommandBuffers", self.device, made("VkCommandBufferAllocateInfo", commandPool=pool,
            level=vk.VK_COMMAND_BUFFER_LEVEL_PRIMARY, commandBufferCount=1), self.commands)
        self.times = self.create("vkCreateQueryPool", ctypes.c_uint64, made("VkQueryPoolCreateInfo",
            queryType=vk.VK_QUERY_TYPE_TIMESTAMP, queryCount=2))
        self.compiler = compiler or Compiler()

    def call(self, name, *args):
        function = getattr(self.dll, name)
        shapes = (ctypes.Structure, ctypes.Array)
        wrapped = []
        for a in args:
            by_place = isinstance(a, shapes) or (isinstance(a, ctypes._SimpleCData) and a in self._outputs(name, args))
            wrapped.append(ctypes.byref(a) if by_place else a)
        function.restype = ctypes.c_int32 if name.startswith(("vkCreate", "vkAllocate", "vkEnumerate", "vkBind", "vkMap",
            "vkQueue", "vkBegin", "vkEnd", "vkGetQuery")) else None
        result = function(*wrapped)
        if result:
            raise RuntimeError(f"{name} answered {result}")

    @staticmethod
    def _outputs(name, args):
        """The handles and counts a function fills in: its last argument, or the count before the list."""
        if name.startswith(("vkCreate", "vkAllocate", "vkGetDeviceQueue", "vkMap")):
            return [args[-1]]
        return [args[1]] if name.startswith("vkEnumerate") else []

    def create(self, name, kind, info, parent=None):
        handle = kind()
        parent = parent or getattr(self, "device", None)
        self.call(name, *([parent] if parent else []), info, None, handle)
        return handle

    def memory(self, needs, host=False, read=False):
        """read: for what the processor reads back, which is slow out of the card's own memory."""
        flags = vk.VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | vk.VK_MEMORY_PROPERTY_HOST_COHERENT_BIT if host else 0
        best = vk.VK_MEMORY_PROPERTY_HOST_CACHED_BIT if read else vk.VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT
        for wanted in (flags | best, flags):
            for i in range(self.memories.memoryTypeCount):
                if needs.memoryTypeBits >> i & 1 and self.memories.memoryTypes[i].propertyFlags & wanted == wanted:
                    return self.create("vkAllocateMemory", ctypes.c_uint64,
                        made("VkMemoryAllocateInfo", allocationSize=needs.size, memoryTypeIndex=i))
        raise RuntimeError("no memory of the kind")

    def submit(self, record):
        """What `record` writes into the command buffer, done; the milliseconds it took."""
        self.call("vkBeginCommandBuffer", self.commands,
            made("VkCommandBufferBeginInfo", flags=vk.VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT))
        self.call("vkCmdResetQueryPool", self.commands, self.times, 0, 2)
        self.call("vkCmdWriteTimestamp", self.commands, vk.VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, self.times, 0)
        record(self.commands)
        self.barrier()
        self.call("vkCmdWriteTimestamp", self.commands, vk.VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, self.times, 1)
        self.call("vkEndCommandBuffer", self.commands)
        lists = listed([self.commands])
        self.call("vkQueueSubmit", self.queue, 1, made("VkSubmitInfo", commandBufferCount=1, pCommandBuffers=lists),
            ctypes.c_uint64(0))
        self.call("vkQueueWaitIdle", self.queue)
        stamps = (ctypes.c_uint64 * 2)()
        self.call("vkGetQueryPoolResults", self.device, self.times, 0, 2, ctypes.c_size_t(16), stamps, ctypes.c_uint64(8),
            vk.VK_QUERY_RESULT_64_BIT | vk.VK_QUERY_RESULT_WAIT_BIT)
        return (stamps[1] - stamps[0]) * self.about.limits.timestampPeriod * 1e-6

    def barrier(self):
        everything = vk.VK_ACCESS_MEMORY_READ_BIT | vk.VK_ACCESS_MEMORY_WRITE_BIT
        stages = vk.VK_PIPELINE_STAGE_ALL_COMMANDS_BIT
        self.call("vkCmdPipelineBarrier", self.commands, stages, stages, 0, 1,
            made("VkMemoryBarrier", srcAccessMask=everything, dstAccessMask=everything), 0, None, 0, None)

    def buffer(self, data, read=False):
        return Buffer(self, data, read)

    def image(self, shape, kind="f2", layers=False, cube=False):
        return Image(self, shape, kind, layers, cube)

    def sampler(self, linear=True, wrap=True, less=False):
        filters = vk.VK_FILTER_LINEAR if linear else vk.VK_FILTER_NEAREST
        address = vk.VK_SAMPLER_ADDRESS_MODE_REPEAT if wrap else vk.VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE
        return self.create("vkCreateSampler", ctypes.c_uint64, made("VkSamplerCreateInfo", magFilter=filters,
            minFilter=filters, addressModeU=address, addressModeV=address, addressModeW=address, maxLod=16.0,
            compareEnable=int(less), compareOp=vk.VK_COMPARE_OP_LESS_OR_EQUAL))

    def shader(self, name, defines=()):
        return Shader(self, self.compiler.compile(name, defines))


class Buffer:
    """Memory the processor and the card both see, as an array."""

    def __init__(self, gpu, data, read=False):
        data = np.ascontiguousarray(data)
        usage = vk.VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | vk.VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | \
            vk.VK_BUFFER_USAGE_TRANSFER_SRC_BIT | vk.VK_BUFFER_USAGE_TRANSFER_DST_BIT
        self.handle = gpu.create("vkCreateBuffer", ctypes.c_uint64,
            made("VkBufferCreateInfo", size=max(data.nbytes, 16), usage=usage))
        needs = vk.VkMemoryRequirements()
        gpu.call("vkGetBufferMemoryRequirements", gpu.device, self.handle, needs)
        memory = gpu.memory(needs, True, read)
        gpu.call("vkBindBufferMemory", gpu.device, self.handle, memory, ctypes.c_uint64(0))
        place = ctypes.c_void_p()
        gpu.call("vkMapMemory", gpu.device, memory, ctypes.c_uint64(0), ctypes.c_uint64(needs.size), 0, place)
        self.array = np.frombuffer((ctypes.c_uint8 * data.nbytes).from_address(place.value), data.dtype).reshape(data.shape)
        self.array[...] = data


class Image:
    """A picture or a volume of zeros: shape = ([depth or layers,] height, width, channels); a cube is its six faces."""

    def __init__(self, gpu, shape, kind="f2", layers=False, cube=False):
        self.gpu, self.shape, self.kind = gpu, shape, kind
        *deep, height, width, channels = shape
        deep = deep[0] if deep else 1
        solid = len(shape) == 4 and not layers and not cube
        self.extent = (width, height, deep if solid else 1)
        self.layers = 1 if solid else deep
        usage = vk.VK_IMAGE_USAGE_SAMPLED_BIT | vk.VK_IMAGE_USAGE_STORAGE_BIT | vk.VK_IMAGE_USAGE_TRANSFER_SRC_BIT | \
            vk.VK_IMAGE_USAGE_TRANSFER_DST_BIT
        form = vk.constants[FORMATS[kind, channels]]
        self.handle = gpu.create("vkCreateImage", ctypes.c_uint64, made("VkImageCreateInfo",
            flags=vk.VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT if cube else 0,
            imageType=vk.VK_IMAGE_TYPE_3D if solid else vk.VK_IMAGE_TYPE_2D, format=form,
            extent=vk.VkExtent3D(*self.extent), mipLevels=1, arrayLayers=self.layers,
            samples=vk.VK_SAMPLE_COUNT_1_BIT, usage=usage))
        needs = vk.VkMemoryRequirements()
        gpu.call("vkGetImageMemoryRequirements", gpu.device, self.handle, needs)
        gpu.call("vkBindImageMemory", gpu.device, self.handle, gpu.memory(needs), ctypes.c_uint64(0))
        self.whole = vk.VkImageSubresourceRange(vk.VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, self.layers)
        self.view = gpu.create("vkCreateImageView", ctypes.c_uint64, made("VkImageViewCreateInfo", image=self.handle.value,
            viewType=vk.VK_IMAGE_VIEW_TYPE_3D if solid else vk.VK_IMAGE_VIEW_TYPE_CUBE if cube else
            vk.VK_IMAGE_VIEW_TYPE_2D_ARRAY if layers else vk.VK_IMAGE_VIEW_TYPE_2D,
            format=form, subresourceRange=self.whole))

        def lay(commands):
            everything = vk.VK_ACCESS_MEMORY_READ_BIT | vk.VK_ACCESS_MEMORY_WRITE_BIT
            stages = vk.VK_PIPELINE_STAGE_ALL_COMMANDS_BIT
            gpu.call("vkCmdPipelineBarrier", commands, stages, stages, 0, 0, None, 0, None, 1, made("VkImageMemoryBarrier",
                dstAccessMask=everything, oldLayout=vk.VK_IMAGE_LAYOUT_UNDEFINED, newLayout=vk.VK_IMAGE_LAYOUT_GENERAL,
                srcQueueFamilyIndex=vk.VK_QUEUE_FAMILY_IGNORED, dstQueueFamilyIndex=vk.VK_QUEUE_FAMILY_IGNORED,
                image=self.handle.value, subresourceRange=self.whole))
            gpu.call("vkCmdClearColorImage", commands, self.handle, vk.VK_IMAGE_LAYOUT_GENERAL, vk.VkClearColorValue(), 1,
                self.whole)
        gpu.submit(lay)
        self.staging = gpu.buffer(np.zeros(shape, kind), read=True)

    def _region(self):
        return made("VkBufferImageCopy", imageSubresource=vk.VkImageSubresourceLayers(vk.VK_IMAGE_ASPECT_COLOR_BIT, 0, 0,
            self.layers), imageExtent=vk.VkExtent3D(*self.extent))

    def write(self, data):
        self.staging.array[...] = data
        self.gpu.submit(lambda commands: self.gpu.call("vkCmdCopyBufferToImage", commands, self.staging.handle, self.handle,
            vk.VK_IMAGE_LAYOUT_GENERAL, 1, self._region()))
        return self

    def read(self):
        self.gpu.submit(lambda commands: self.gpu.call("vkCmdCopyImageToBuffer", commands, self.handle,
            vk.VK_IMAGE_LAYOUT_GENERAL, self.staging.handle, 1, self._region()))
        return self.staging.array.copy()


class Compiler:
    """The engine's shaders of a tree, by the engine's arguments; what a shader does not read is left out of it."""

    def __init__(self, unpack=None, loose=linkage.DEFAULT_LOOSE):
        tree = linkage.Tree(unpack or linkage.find("unpacked"), loose)
        dxc = linkage.Dxc(tree, library=tuple(a for a in linkage.LIBRARY_ARGS if a != "-fspv-preserve-bindings"))
        self.modules = {}
        self.builder = linkage.Builder(dxc, tree, linkage.session_model("6_6"), 0, self.modules.__setitem__)

    def compile(self, name, defines=()):
        built = self.builder.build("cs", name, tuple(defines))
        if built.missing or built.error:
            raise RuntimeError(f"{name}.cs: {built.error or 'there is no such shader'}")
        return self.modules[built.digest]


class Shader:
    def __init__(self, gpu, code):
        self.gpu = gpu
        self._reflect(code)
        words = np.frombuffer(code, np.uint32)
        module = gpu.create("vkCreateShaderModule", ctypes.c_uint64,
            made("VkShaderModuleCreateInfo", codeSize=len(code), pCode=words.ctypes.data))
        layouts = [made("VkDescriptorSetLayoutBinding", binding=binding, descriptorType=kind, descriptorCount=1,
            stageFlags=vk.VK_SHADER_STAGE_COMPUTE_BIT) for binding, kind in self.resources.values()]
        self.set_layout = gpu.create("vkCreateDescriptorSetLayout", ctypes.c_uint64, made("VkDescriptorSetLayoutCreateInfo",
            bindingCount=len(layouts), pBindings=listed(layouts)))
        self.layout = gpu.create("vkCreatePipelineLayout", ctypes.c_uint64, made("VkPipelineLayoutCreateInfo",
            setLayoutCount=1, pSetLayouts=listed([self.set_layout])))
        entry = ctypes.create_string_buffer(b"main")
        stage = made("VkPipelineShaderStageCreateInfo", stage=vk.VK_SHADER_STAGE_COMPUTE_BIT, module=module.value, pName=entry)
        self.pipeline = ctypes.c_uint64()
        gpu.call("vkCreateComputePipelines", gpu.device, ctypes.c_uint64(0), 1,
            made("VkComputePipelineCreateInfo", stage=stage, layout=self.layout.value), None, self.pipeline)
        sizes = [made("VkDescriptorPoolSize", type=kind, descriptorCount=1) for _, kind in self.resources.values()]
        pool = gpu.create("vkCreateDescriptorPool", ctypes.c_uint64, made("VkDescriptorPoolCreateInfo", maxSets=1,
            poolSizeCount=len(sizes), pPoolSizes=listed(sizes)))
        self.set = ctypes.c_uint64()
        gpu.call("vkAllocateDescriptorSets", gpu.device, made("VkDescriptorSetAllocateInfo", descriptorPool=pool.value,
            descriptorSetCount=1, pSetLayouts=listed([self.set_layout])), self.set)
        self.constants = {block: gpu.buffer(np.zeros(size, np.uint8)) for block, size in self.blocks.items()}

    def _reflect(self, code):
        """The resources by name - (binding, kind) -, the sizes of the blocks of constants and the constants' places in them."""
        names, members, bindings, offsets, types, variables = {}, {}, {}, {}, {}, []
        words = struct.unpack(f"<{len(code) // 4}I", code)
        i = 5
        while i < len(words):
            count, op = words[i] >> 16, words[i] & 0xFFFF
            ins = words[i:i + count]
            text = lambda at: struct.pack(f"<{count - at}I", *ins[at:]).split(b"\0", 1)[0].decode()
            if op == 5:
                names[ins[1]] = text(2)
            elif op == 6:
                members[ins[1], ins[2]] = text(3)
            elif op == 71 and ins[2] == 33:
                bindings[ins[1]] = ins[3]
            elif op == 72 and ins[3] == 35:
                offsets[ins[1], ins[2]] = ins[4]
            elif op in (25, 26, 30, 32):
                types[ins[1]] = (op,) + ins[2:]
            elif op == 59:
                variables.append(ins)
            i += count
        self.resources, self.places, self.blocks = {}, {}, {}
        for ins in variables:
            if ins[2] not in bindings:
                continue
            target = types[types[ins[1]][2]] if types[ins[1]][2] in types else None
            storage, block = ins[3], types[ins[1]][2]
            if storage == 2:
                kind = vk.VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER
                inside = {name: offsets[owner, index] for (owner, index), name in members.items() if owner == block}
                self.places.update({name: (names[ins[2]], at) for name, at in inside.items()})
                self.blocks[names[ins[2]]] = max(inside.values(), default=61440) + 4096
            elif storage == 12:
                kind = vk.VK_DESCRIPTOR_TYPE_STORAGE_BUFFER
            elif target[0] == 26:
                kind = vk.VK_DESCRIPTOR_TYPE_SAMPLER
            else:
                kind = vk.VK_DESCRIPTOR_TYPE_STORAGE_IMAGE if target[6] == 2 else vk.VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE
            self.resources[names[ins[2]]] = (bindings[ins[2]], kind)

    def run(self, groups, constants=None, resources=None):
        """One dispatch; the milliseconds of the card."""
        gpu, given, writes = self.gpu, dict(resources or {}), []
        for name, value in (constants or {}).items():
            if name in self.places:
                block, at = self.places[name]
                raw = np.asarray(value, np.float32).tobytes()
                self.constants[block].array[at:at + len(raw)] = np.frombuffer(raw, np.uint8)
        for name, (binding, kind) in self.resources.items():
            about = dict(dstSet=self.set.value, dstBinding=binding, descriptorCount=1, descriptorType=kind)
            what = self.constants[name] if kind == vk.VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER else given.get(name)
            if what is None:
                raise RuntimeError(f"the shader reads {name}, and nothing was given for it")
            if isinstance(what, Buffer):
                about["pBufferInfo"] = made("VkDescriptorBufferInfo", buffer=what.handle.value, range=2**64 - 1)
            elif isinstance(what, Image):
                about["pImageInfo"] = made("VkDescriptorImageInfo", imageView=what.view.value,
                    imageLayout=vk.VK_IMAGE_LAYOUT_GENERAL)
            else:
                about["pImageInfo"] = made("VkDescriptorImageInfo", sampler=what.value)
            writes.append(made("VkWriteDescriptorSet", **about))
        gpu.call("vkUpdateDescriptorSets", gpu.device, len(writes), listed(writes), 0, None)

        def record(commands):
            point = vk.VK_PIPELINE_BIND_POINT_COMPUTE
            gpu.call("vkCmdBindPipeline", commands, point, self.pipeline)
            gpu.call("vkCmdBindDescriptorSets", commands, point, self.layout, 0, 1, listed([self.set]), 0, None)
            gpu.call("vkCmdDispatch", commands, *groups)
        return gpu.submit(record)


if __name__ == "__main__":
    sys.exit(f"{Gpu().name}: a module for the checks beside it, see the text at its head")
