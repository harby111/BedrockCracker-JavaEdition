#pragma once

#include <cstdint>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace nb {

struct GpuCheck {
    uint64_t hash;
    uint64_t condition;
    uint64_t offset;
};

// Optional OpenCL 1.1 backend. OpenCL is loaded dynamically so CPU-only
// builds do not need an SDK, import library, or GPU driver at link time.
class GpuFilter {
public:
    GpuFilter() = default;
    ~GpuFilter() { shutdown(); }

    GpuFilter(const GpuFilter&) = delete;
    GpuFilter& operator=(const GpuFilter&) = delete;

    bool initialize(const std::vector<std::vector<GpuCheck>>& layers,
                    uint32_t maxOutputCandidates,
                    std::string& error) {
#if defined(_WIN32)
        shutdown();
        if (maxOutputCandidates == 0) {
            error = "GPU output capacity cannot be zero";
            return false;
        }
        maxOutputCandidates_ = maxOutputCandidates;

        module_ = LoadLibraryW(L"OpenCL.dll");
        if (!module_) {
            error = "OpenCL.dll was not found. Install an NVIDIA driver that supports OpenCL.";
            return false;
        }
        if (!loadApi(error)) {
            shutdown();
            return false;
        }

        cl_uint platformCount = 0;
        cl_int rc = api_.getPlatformIDs(0, nullptr, &platformCount);
        if (rc != CL_SUCCESS || platformCount == 0) {
            error = "No OpenCL platform is available (error " + std::to_string(rc) + ")";
            shutdown();
            return false;
        }
        std::vector<cl_platform_id> platforms(platformCount);
        rc = api_.getPlatformIDs(platformCount, platforms.data(), nullptr);
        if (rc != CL_SUCCESS) {
            error = "Could not enumerate OpenCL platforms (error " + std::to_string(rc) + ")";
            shutdown();
            return false;
        }

        for (cl_platform_id platform : platforms) {
            cl_uint deviceCount = 0;
            rc = api_.getDeviceIDs(platform, CL_DEVICE_TYPE_GPU, 0, nullptr, &deviceCount);
            if (rc != CL_SUCCESS || deviceCount == 0) continue;
            std::vector<cl_device_id> devices(deviceCount);
            rc = api_.getDeviceIDs(platform, CL_DEVICE_TYPE_GPU, deviceCount, devices.data(), nullptr);
            if (rc == CL_SUCCESS && !devices.empty()) {
                platform_ = platform;
                device_ = devices.front();
                break;
            }
        }
        if (!device_) {
            error = "No OpenCL-compatible GPU was found";
            shutdown();
            return false;
        }

        deviceName_ = deviceString(CL_DEVICE_NAME);
        const std::string deviceVersion = deviceString(CL_DEVICE_VERSION);
        if (!deviceVersion.empty()) deviceName_ += " (" + deviceVersion + ")";

        const cl_context_properties properties[] = {
            CL_CONTEXT_PLATFORM,
            reinterpret_cast<cl_context_properties>(platform_),
            0
        };
        cl_int createError = CL_SUCCESS;
        context_ = api_.createContext(properties, 1, &device_, nullptr, nullptr, &createError);
        if (!context_ || createError != CL_SUCCESS) {
            error = "Could not create OpenCL context (error " + std::to_string(createError) + ")";
            shutdown();
            return false;
        }

        queue_ = api_.createCommandQueue(context_, device_, 0, &createError);
        if (!queue_ || createError != CL_SUCCESS) {
            error = "Could not create OpenCL command queue (error " + std::to_string(createError) + ")";
            shutdown();
            return false;
        }

        const char* source = kernelSource();
        program_ = api_.createProgramWithSource(context_, 1, &source, nullptr, &createError);
        if (!program_ || createError != CL_SUCCESS) {
            error = "Could not create OpenCL program (error " + std::to_string(createError) + ")";
            shutdown();
            return false;
        }
        rc = api_.buildProgram(program_, 1, &device_, nullptr, nullptr, nullptr);
        if (rc != CL_SUCCESS) {
            error = "Could not compile the OpenCL filter kernel (error " + std::to_string(rc) + ")";
            size_t logSize = 0;
            if (api_.getProgramBuildInfo(program_, device_, CL_PROGRAM_BUILD_LOG, 0, nullptr, &logSize) == CL_SUCCESS && logSize) {
                std::string log(logSize, '\0');
                if (api_.getProgramBuildInfo(program_, device_, CL_PROGRAM_BUILD_LOG, logSize, &log[0], nullptr) == CL_SUCCESS)
                    error += ": " + log;
            }
            shutdown();
            return false;
        }

        kernel_ = api_.createKernel(program_, "filter_tree_batch", &createError);
        if (!kernel_ || createError != CL_SUCCESS) {
            error = "Could not create OpenCL filter kernel (error " + std::to_string(createError) + ")";
            shutdown();
            return false;
        }

        std::vector<GpuCheck> flat;
        std::vector<uint32_t> offsets(14, 0);
        for (size_t level = 0; level < 13; ++level) {
            if (level < layers.size()) {
                for (const GpuCheck& check : layers[level]) flat.push_back(check);
            }
            if (flat.size() > 0xFFFFFFFFULL) {
                error = "Too many GPU filter checks";
                shutdown();
                return false;
            }
            offsets[level + 1] = static_cast<uint32_t>(flat.size());
        }

        // OpenCL does not permit zero-sized buffers. A default Check is inert:
        // its condition is zero, so it can never reject a candidate.
        if (flat.empty()) flat.push_back(GpuCheck{0, 0, 0});
        checksBuffer_ = api_.createBuffer(context_, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR,
                                          flat.size() * sizeof(GpuCheck), flat.data(), &createError);
        if (!checksBuffer_ || createError != CL_SUCCESS) {
            error = "Could not allocate OpenCL filter buffer (error " + std::to_string(createError) + ")";
            shutdown();
            return false;
        }
        offsetsBuffer_ = api_.createBuffer(context_, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR,
                                           offsets.size() * sizeof(uint32_t), offsets.data(), &createError);
        if (!offsetsBuffer_ || createError != CL_SUCCESS) {
            error = "Could not allocate OpenCL layer index buffer (error " + std::to_string(createError) + ")";
            shutdown();
            return false;
        }
        outputBuffer_ = api_.createBuffer(context_, CL_MEM_WRITE_ONLY,
                                          static_cast<size_t>(maxOutputCandidates_) * sizeof(uint64_t),
                                          nullptr, &createError);
        if (!outputBuffer_ || createError != CL_SUCCESS) {
            error = "Could not allocate OpenCL candidate buffer (error " + std::to_string(createError) + ")";
            shutdown();
            return false;
        }
        countersBuffer_ = api_.createBuffer(context_, CL_MEM_READ_WRITE,
                                            2 * sizeof(uint32_t), nullptr, &createError);
        if (!countersBuffer_ || createError != CL_SUCCESS) {
            error = "Could not allocate OpenCL counter buffer (error " + std::to_string(createError) + ")";
            shutdown();
            return false;
        }
        scratch_.resize(maxOutputCandidates_);
        return true;
#else
        (void)layers;
        (void)maxOutputCandidates;
        error = "The OpenCL GPU backend is currently available only in the Windows build";
        return false;
#endif
    }

    bool process(uint64_t base, uint32_t groupCount,
                 std::vector<uint64_t>& candidates, std::string& error) {
#if defined(_WIN32)
        candidates.clear();
        if (!kernel_ || groupCount == 0) return true;
        if (groupCount > kMaxGroupsPerBatch) {
            error = "GPU batch is larger than the supported batch size";
            return false;
        }
        cl_int rc = CL_SUCCESS;
        const cl_ulong baseArg = static_cast<cl_ulong>(base);
        const cl_uint countArg = static_cast<cl_uint>(groupCount);
        const cl_uint capacityArg = static_cast<cl_uint>(maxOutputCandidates_);
        rc = api_.setKernelArg(kernel_, 0, sizeof(checksBuffer_), &checksBuffer_);
        if (rc == CL_SUCCESS) rc = api_.setKernelArg(kernel_, 1, sizeof(offsetsBuffer_), &offsetsBuffer_);
        if (rc == CL_SUCCESS) rc = api_.setKernelArg(kernel_, 2, sizeof(baseArg), &baseArg);
        if (rc == CL_SUCCESS) rc = api_.setKernelArg(kernel_, 3, sizeof(countArg), &countArg);
        if (rc == CL_SUCCESS) rc = api_.setKernelArg(kernel_, 4, sizeof(outputBuffer_), &outputBuffer_);
        if (rc == CL_SUCCESS) rc = api_.setKernelArg(kernel_, 5, sizeof(countersBuffer_), &countersBuffer_);
        if (rc == CL_SUCCESS) rc = api_.setKernelArg(kernel_, 6, sizeof(capacityArg), &capacityArg);
        if (rc != CL_SUCCESS) {
            error = "Could not set OpenCL kernel arguments (error " + std::to_string(rc) + ")";
            return false;
        }

        const uint32_t zeroCounters[2] = {0, 0};
        rc = api_.enqueueWriteBuffer(queue_, countersBuffer_, CL_TRUE, 0,
                                     sizeof(zeroCounters), zeroCounters, 0, nullptr, nullptr);
        if (rc != CL_SUCCESS) {
            error = "Could not reset OpenCL counters (error " + std::to_string(rc) + ")";
            return false;
        }

        const size_t globalSize = groupCount;
        rc = api_.enqueueNDRangeKernel(queue_, kernel_, 1, nullptr, &globalSize, nullptr,
                                       0, nullptr, nullptr);
        if (rc != CL_SUCCESS) {
            error = "OpenCL kernel launch failed (error " + std::to_string(rc) + ")";
            return false;
        }

        uint32_t counters[2] = {0, 0};
        rc = api_.enqueueReadBuffer(queue_, countersBuffer_, CL_TRUE, 0,
                                    sizeof(counters), counters, 0, nullptr, nullptr);
        if (rc != CL_SUCCESS) {
            error = "Could not read OpenCL result counters (error " + std::to_string(rc) + ")";
            return false;
        }
        if (counters[1] != 0 || counters[0] > maxOutputCandidates_) {
            error = "GPU candidate buffer overflow; this batch will be rechecked by the CPU";
            return false;
        }
        if (counters[0] == 0) return true;

        rc = api_.enqueueReadBuffer(queue_, outputBuffer_, CL_TRUE, 0,
                                    static_cast<size_t>(counters[0]) * sizeof(uint64_t),
                                    scratch_.data(), 0, nullptr, nullptr);
        if (rc != CL_SUCCESS) {
            error = "Could not read OpenCL candidates (error " + std::to_string(rc) + ")";
            return false;
        }
        candidates.assign(scratch_.begin(), scratch_.begin() + counters[0]);
        return true;
#else
        (void)base;
        (void)groupCount;
        (void)candidates;
        error = "OpenCL is unavailable in this build";
        return false;
#endif
    }

    const std::string& deviceName() const { return deviceName_; }

private:
#if defined(_WIN32)
    typedef int32_t cl_int;
    typedef uint32_t cl_uint;
    typedef uint32_t cl_bool;
    typedef uint64_t cl_ulong;
    typedef uint64_t cl_bitfield;
    typedef cl_bitfield cl_device_type;
    typedef cl_bitfield cl_mem_flags;
    typedef cl_bitfield cl_command_queue_properties;
    typedef intptr_t cl_context_properties;
    struct _cl_platform_id;
    struct _cl_device_id;
    struct _cl_context;
    struct _cl_command_queue;
    struct _cl_program;
    struct _cl_kernel;
    struct _cl_mem;
    typedef _cl_platform_id* cl_platform_id;
    typedef _cl_device_id* cl_device_id;
    typedef _cl_context* cl_context;
    typedef _cl_command_queue* cl_command_queue;
    typedef _cl_program* cl_program;
    typedef _cl_kernel* cl_kernel;
    typedef _cl_mem* cl_mem;

    enum {
        CL_SUCCESS = 0,
        CL_DEVICE_NOT_FOUND = -1,
        CL_DEVICE_TYPE_GPU = 1 << 2,
        CL_DEVICE_NAME = 0x102B,
        CL_DEVICE_VERSION = 0x102F,
        CL_CONTEXT_PLATFORM = 0x1084,
        CL_PROGRAM_BUILD_LOG = 0x1183,
        CL_TRUE = 1
    };
    static const cl_mem_flags CL_MEM_READ_WRITE = 1ULL << 0;
    static const cl_mem_flags CL_MEM_WRITE_ONLY = 1ULL << 1;
    static const cl_mem_flags CL_MEM_READ_ONLY = 1ULL << 2;
    static const cl_mem_flags CL_MEM_COPY_HOST_PTR = 1ULL << 5;
    static const uint32_t kMaxGroupsPerBatch = 1U << 18;

    typedef void (__stdcall *ContextNotify)(const char*, const void*, size_t, void*);
    typedef void (__stdcall *ProgramNotify)(cl_program, void*);
    struct Api {
        cl_int (__stdcall *getPlatformIDs)(cl_uint, cl_platform_id*, cl_uint*) = nullptr;
        cl_int (__stdcall *getDeviceIDs)(cl_platform_id, cl_device_type, cl_uint, cl_device_id*, cl_uint*) = nullptr;
        cl_int (__stdcall *getDeviceInfo)(cl_device_id, cl_uint, size_t, void*, size_t*) = nullptr;
        cl_context (__stdcall *createContext)(const cl_context_properties*, cl_uint, const cl_device_id*,
                                               ContextNotify, void*, cl_int*) = nullptr;
        cl_command_queue (__stdcall *createCommandQueue)(cl_context, cl_device_id,
                                                          cl_command_queue_properties, cl_int*) = nullptr;
        cl_program (__stdcall *createProgramWithSource)(cl_context, cl_uint, const char**,
                                                          const size_t*, cl_int*) = nullptr;
        cl_int (__stdcall *buildProgram)(cl_program, cl_uint, const cl_device_id*, const char*,
                                         ProgramNotify, void*) = nullptr;
        cl_int (__stdcall *getProgramBuildInfo)(cl_program, cl_device_id, cl_uint,
                                                size_t, void*, size_t*) = nullptr;
        cl_kernel (__stdcall *createKernel)(cl_program, const char*, cl_int*) = nullptr;
        cl_mem (__stdcall *createBuffer)(cl_context, cl_mem_flags, size_t, void*, cl_int*) = nullptr;
        cl_int (__stdcall *setKernelArg)(cl_kernel, cl_uint, size_t, const void*) = nullptr;
        cl_int (__stdcall *enqueueWriteBuffer)(cl_command_queue, cl_mem, cl_bool, size_t, size_t,
                                               const void*, cl_uint, const void*, void*) = nullptr;
        cl_int (__stdcall *enqueueNDRangeKernel)(cl_command_queue, cl_kernel, cl_uint,
                                                 const size_t*, const size_t*, const size_t*,
                                                 cl_uint, const void*, void*) = nullptr;
        cl_int (__stdcall *enqueueReadBuffer)(cl_command_queue, cl_mem, cl_bool, size_t, size_t,
                                              void*, cl_uint, const void*, void*) = nullptr;
        cl_int (__stdcall *releaseMemObject)(cl_mem) = nullptr;
        cl_int (__stdcall *releaseKernel)(cl_kernel) = nullptr;
        cl_int (__stdcall *releaseProgram)(cl_program) = nullptr;
        cl_int (__stdcall *releaseCommandQueue)(cl_command_queue) = nullptr;
        cl_int (__stdcall *releaseContext)(cl_context) = nullptr;
    } api_;

    HMODULE module_ = nullptr;
    cl_platform_id platform_ = nullptr;
    cl_device_id device_ = nullptr;
    cl_context context_ = nullptr;
    cl_command_queue queue_ = nullptr;
    cl_program program_ = nullptr;
    cl_kernel kernel_ = nullptr;
    cl_mem checksBuffer_ = nullptr;
    cl_mem offsetsBuffer_ = nullptr;
    cl_mem outputBuffer_ = nullptr;
    cl_mem countersBuffer_ = nullptr;
    uint32_t maxOutputCandidates_ = 0;
    std::vector<uint64_t> scratch_;

    template <typename T>
    bool loadSymbol(T& target, const char* name, std::string& error) {
        target = reinterpret_cast<T>(GetProcAddress(module_, name));
        if (!target) {
            error = std::string("OpenCL runtime is missing ") + name;
            return false;
        }
        return true;
    }

    bool loadApi(std::string& error) {
#define NB_LOAD_CL(member, symbol) if (!loadSymbol(api_.member, symbol, error)) return false
        NB_LOAD_CL(getPlatformIDs, "clGetPlatformIDs");
        NB_LOAD_CL(getDeviceIDs, "clGetDeviceIDs");
        NB_LOAD_CL(getDeviceInfo, "clGetDeviceInfo");
        NB_LOAD_CL(createContext, "clCreateContext");
        NB_LOAD_CL(createCommandQueue, "clCreateCommandQueue");
        NB_LOAD_CL(createProgramWithSource, "clCreateProgramWithSource");
        NB_LOAD_CL(buildProgram, "clBuildProgram");
        NB_LOAD_CL(getProgramBuildInfo, "clGetProgramBuildInfo");
        NB_LOAD_CL(createKernel, "clCreateKernel");
        NB_LOAD_CL(createBuffer, "clCreateBuffer");
        NB_LOAD_CL(setKernelArg, "clSetKernelArg");
        NB_LOAD_CL(enqueueWriteBuffer, "clEnqueueWriteBuffer");
        NB_LOAD_CL(enqueueNDRangeKernel, "clEnqueueNDRangeKernel");
        NB_LOAD_CL(enqueueReadBuffer, "clEnqueueReadBuffer");
        NB_LOAD_CL(releaseMemObject, "clReleaseMemObject");
        NB_LOAD_CL(releaseKernel, "clReleaseKernel");
        NB_LOAD_CL(releaseProgram, "clReleaseProgram");
        NB_LOAD_CL(releaseCommandQueue, "clReleaseCommandQueue");
        NB_LOAD_CL(releaseContext, "clReleaseContext");
#undef NB_LOAD_CL
        return true;
    }

    std::string deviceString(cl_uint parameter) {
        size_t size = 0;
        if (api_.getDeviceInfo(device_, parameter, 0, nullptr, &size) != CL_SUCCESS || size == 0)
            return std::string();
        std::string value(size, '\0');
        if (api_.getDeviceInfo(device_, parameter, size, &value[0], nullptr) != CL_SUCCESS)
            return std::string();
        while (!value.empty() && value.back() == '\0') value.pop_back();
        return value;
    }

    static const char* kernelSource() {
        return
            "#pragma OPENCL EXTENSION cl_khr_global_int32_base_atomics : enable\n"
            "typedef struct { ulong hash; ulong condition; ulong offset; } GpuCheck;\n"
            "__kernel void filter_tree_batch(\n"
            "    __global const GpuCheck* checks,\n"
            "    __global const uint* layerOffsets,\n"
            "    const ulong base,\n"
            "    const uint groupCount,\n"
            "    __global ulong* output,\n"
            "    __global uint* counters,\n"
            "    const uint outputCapacity) {\n"
            "  size_t gid = get_global_id(0);\n"
            "  if (gid >= groupCount) return;\n"
            "  ulong root = base + ((ulong)gid << 12);\n"
            "  ulong upper = root;\n"
            "  ulong parentUpper[12];\n"
            "  uchar childState[12];\n"
            "  for (uint i = 0; i < 12; ++i) childState[i] = 0;\n"
            "  uint depth = 0;\n"
            "  while (1) {\n"
            "    uint rejected = 0;\n"
            "    for (uint j = layerOffsets[depth]; j < layerOffsets[depth + 1]; ++j) {\n"
            "      GpuCheck c = checks[j];\n"
            "      ulong value = (((upper ^ c.hash) * 0x5DEECE66DUL) + c.offset) & 0xFFFFFFFFFFFFUL;\n"
            "      if (value < c.condition) { rejected = 1; break; }\n"
            "    }\n"
            "    if (!rejected) {\n"
            "      if (depth == 12) {\n"
            "        uint slot = atomic_inc((volatile __global uint*)&counters[0]);\n"
            "        if (slot < outputCapacity) output[slot] = upper;\n"
            "        else atomic_or((volatile __global uint*)&counters[1], 1U);\n"
            "      } else {\n"
            "        parentUpper[depth] = upper;\n"
            "        childState[depth] = 1;\n"
            "        ++depth;\n"
            "        upper = parentUpper[depth - 1];\n"
            "        if (depth < 12) childState[depth] = 0;\n"
            "        continue;\n"
            "      }\n"
            "    }\n"
            "    while (depth > 0) {\n"
            "      --depth;\n"
            "      if (childState[depth] == 1) {\n"
            "        childState[depth] = 2;\n"
            "        upper = parentUpper[depth] + ((ulong)1 << (11 - depth));\n"
            "        ++depth;\n"
            "        if (depth < 12) childState[depth] = 0;\n"
            "        goto next_node;\n"
            "      }\n"
            "      childState[depth] = 0;\n"
            "    }\n"
            "    break;\n"
            "  next_node: ;\n"
            "  }\n"
            "}\n";
    }

    void shutdown() {
        if (module_) {
            if (checksBuffer_ && api_.releaseMemObject) api_.releaseMemObject(checksBuffer_);
            if (offsetsBuffer_ && api_.releaseMemObject) api_.releaseMemObject(offsetsBuffer_);
            if (outputBuffer_ && api_.releaseMemObject) api_.releaseMemObject(outputBuffer_);
            if (countersBuffer_ && api_.releaseMemObject) api_.releaseMemObject(countersBuffer_);
            if (kernel_ && api_.releaseKernel) api_.releaseKernel(kernel_);
            if (program_ && api_.releaseProgram) api_.releaseProgram(program_);
            if (queue_ && api_.releaseCommandQueue) api_.releaseCommandQueue(queue_);
            if (context_ && api_.releaseContext) api_.releaseContext(context_);
            FreeLibrary(module_);
        }
        module_ = nullptr;
        platform_ = nullptr;
        device_ = nullptr;
        context_ = nullptr;
        queue_ = nullptr;
        program_ = nullptr;
        kernel_ = nullptr;
        checksBuffer_ = nullptr;
        offsetsBuffer_ = nullptr;
        outputBuffer_ = nullptr;
        countersBuffer_ = nullptr;
        maxOutputCandidates_ = 0;
        scratch_.clear();
        deviceName_.clear();
        api_ = Api();
    }
#else
    void shutdown() {}
#endif
    std::string deviceName_;
};

} // namespace nb
