#include "gpu.h"
#define CL_TARGET_OPENCL_VERSION 120
#include <CL/cl.h>
#include <bit>
#include <numbers>
#include <stdexcept>

namespace {
void require(cl_int err) {
    if (err != CL_SUCCESS)
        throw std::runtime_error("OpenCL Fehler " + std::to_string(err));
}
// One work group per FFT. All butterfly stages stay in local memory.
const char* source = R"CLC(
__kernel void spectrum(__global const float2 *in, __global const float *window,
                       __global const float2 *twiddle,__global float *power,
                       int n, int stride, __local float2 *z) {
    int t=get_local_id(0), frame=get_group_id(0);
    for (int j=t;j<n;j+=128) {
        uint r=0;
        for (int m=n,i=j;m>1;m>>=1,i>>=1) r=(r<<1)|(i&1);
        z[r]=in[frame*stride+j]*window[j];
    }
    for (int step=1;step<n;step*=2) {
        barrier(CLK_LOCAL_MEM_FENCE);
        for (int j=t;j<n/2;j+=128) {
            int k=j&(step-1), i=2*j-k;
            float2 w=twiddle[k*(n/(2*step))],a=z[i],b=z[i+step];
            float2 v=(float2)(b.x*w.x-b.y*w.y,b.y*w.x+b.x*w.y);
            z[i]=a+v;
            z[i+step]=a-v;
        }
    }
    barrier(CLK_LOCAL_MEM_FENCE);
    for (int j=t;j<n;j+=128) {
        float2 v=z[j^(n/2)];
        power[frame*n+j]=dot(v,v);
    }
}
)CLC";
} // namespace
struct GpuFft::Resources {
    std::string name;
    int n = 0;
    cl_context context{};
    cl_command_queue queue{};
    cl_program program{};
    cl_kernel kernel{};
    cl_mem buffers[4]{};
    Trace power;
    ~Resources() {
        for (auto mem : buffers)
            if (mem)
                clReleaseMemObject(mem);
        if (kernel)
            clReleaseKernel(kernel);
        if (program)
            clReleaseProgram(program);
        if (queue)
            clReleaseCommandQueue(queue);
        if (context)
            clReleaseContext(context);
    }
};
GpuFft::~GpuFft() = default;
const std::string& GpuFft::device() const {
    return r->name;
}

GpuFft::GpuFft(std::span<const float> window) : r(std::make_unique<Resources>()) {
    int n = r->n = int(window.size());
    if (n < 128 || n > 4096 || !std::has_single_bit(unsigned(n)))
        throw std::invalid_argument("GPU FFT 128–4096");
    cl_uint count = 0;
    require(clGetPlatformIDs(0, nullptr, &count));
    std::vector<cl_platform_id> platforms(count);
    require(clGetPlatformIDs(count, platforms.data(), nullptr));
    cl_device_id device{};
    for (auto platform : platforms)
        if (clGetDeviceIDs(platform, CL_DEVICE_TYPE_GPU, 1, &device, nullptr) == CL_SUCCESS)
            break;
    if (!device)
        throw std::runtime_error("Keine OpenCL-GPU");
    char name[256] = {};
    require(clGetDeviceInfo(device, CL_DEVICE_NAME, sizeof name, name, nullptr));
    r->name = name;
    cl_int err;
    r->context = clCreateContext(nullptr, 1, &device, nullptr, nullptr, &err);
    require(err);
    r->queue = clCreateCommandQueue(r->context, device, 0, &err);
    require(err);
    r->program = clCreateProgramWithSource(r->context, 1, &source, nullptr, &err);
    require(err);
    if (clBuildProgram(r->program, 1, &device, nullptr, nullptr, nullptr) != CL_SUCCESS) {
        char log[4096] = {};
        clGetProgramBuildInfo(r->program, device, CL_PROGRAM_BUILD_LOG, sizeof log, log, nullptr);
        throw std::runtime_error(std::string("OpenCL Build ") + log);
    }
    r->kernel = clCreateKernel(r->program, "spectrum", &err);
    require(err);
    auto buffer = [&](int i, cl_mem_flags flags, size_t bytes, const void* data = nullptr) {
        r->buffers[i] = clCreateBuffer(r->context, flags | (data ? CL_MEM_COPY_HOST_PTR : 0), bytes,
                                       const_cast<void*>(data), &err);
        require(err);
        require(clSetKernelArg(r->kernel, i, sizeof(cl_mem), &r->buffers[i]));
    };
    std::vector<IQ> twiddle(n / 2);
    for (int k = 0; k < n / 2; k++)
        twiddle[k] = std::polar(1.f, float(-2 * std::numbers::pi * k / n));
    buffer(0, CL_MEM_READ_ONLY, 65536 * sizeof(IQ));
    buffer(1, CL_MEM_READ_ONLY, window.size_bytes(), window.data());
    buffer(2, CL_MEM_READ_ONLY, twiddle.size() * sizeof(IQ), twiddle.data());
    buffer(3, CL_MEM_WRITE_ONLY, 131072 * sizeof(float));
    require(clSetKernelArg(r->kernel, 4, sizeof n, &n));
    require(clSetKernelArg(r->kernel, 6, n * sizeof(IQ), nullptr));
}
std::span<const float> GpuFft::batch(std::span<const IQ> iq, int stride) {
    if (iq.size() > 65536 || iq.size() < size_t(r->n) || (stride != r->n && stride != r->n / 2))
        throw std::invalid_argument("GPU block size");
    size_t frames = 1 + (iq.size() - r->n) / stride, local = 128, global = frames * local;
    r->power.resize(frames * r->n);
    require(clSetKernelArg(r->kernel, 5, sizeof stride, &stride));
    // Queue the upload and kernel together. The final blocking read fences both.
    require(clEnqueueWriteBuffer(r->queue, r->buffers[0], CL_FALSE, 0, iq.size_bytes(), iq.data(), 0, nullptr,
                                 nullptr));
    auto error =
        clEnqueueNDRangeKernel(r->queue, r->kernel, 1, nullptr, &global, &local, 0, nullptr, nullptr);
    if (error == CL_SUCCESS)
        error = clEnqueueReadBuffer(r->queue, r->buffers[3], CL_TRUE, 0, r->power.size() * sizeof(float),
                                    r->power.data(), 0, nullptr, nullptr);
    if (error != CL_SUCCESS) {
        clFinish(r->queue);
        require(error);
    }
    return r->power;
}
