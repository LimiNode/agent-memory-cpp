// Optional lab helper: exact exhaustive spherical assignment, not a library backend.
#include <cublas_v2.h>
#include <cuda_runtime.h>

#include <cmath>
#include <cstdint>

namespace {

constexpr int dimensions = 384;
constexpr int block = 256;
constexpr int tile = 2048;

__global__ void best(const float* scores, int cells, int* result) {
    const auto row = blockIdx.x;
    const auto offset = threadIdx.x;
    __shared__ float values[block];
    __shared__ int indices[block];
    float value = -INFINITY;
    int index = cells;
    for(int i = offset; i < cells; i += block) {
        const auto candidate = scores[static_cast<std::size_t>(row) * cells + i];
        if(candidate > value) {
            value = candidate;
            index = i;
        }
    }
    values[offset] = value;
    indices[offset] = index;
    __syncthreads();
    for(int size = block / 2; size; size /= 2) {
        if(offset < size) {
            const int other = offset + size;
            if(values[other] > values[offset] ||
               (values[other] == values[offset] && indices[other] < indices[offset])) {
                values[offset] = values[other];
                indices[offset] = indices[other];
            }
        }
        __syncthreads();
    }
    if(!offset) result[row] = indices[0];
}

struct Storage {
    float *docs{}, *centroids{}, *scores{};
    int* ids{};
    cublasHandle_t handle{};
    ~Storage() {
        if(handle) cublasDestroy(handle);
        cudaFree(ids);
        cudaFree(scores);
        cudaFree(docs);
        cudaFree(centroids);
    }
};

} // namespace

extern "C" __declspec(dllexport) int assign(const float* docs, int n, const float* cells,
                                            int k, int* out) {
    if(!docs || !cells || !out || n < 1 || n > 1000000 || k < 1 || k > 262144) return 1;
    Storage s;
    const auto db = sizeof(float) * dimensions * n;
    const auto cb = sizeof(float) * dimensions * k;
    if(cudaMalloc(&s.docs, db) != cudaSuccess ||
       cudaMalloc(&s.centroids, cb) != cudaSuccess ||
       cudaMalloc(&s.scores, sizeof(float) * k * tile) != cudaSuccess ||
       cudaMalloc(&s.ids, sizeof(int) * n) != cudaSuccess ||
       cublasCreate(&s.handle) != CUBLAS_STATUS_SUCCESS ||
       cublasSetMathMode(s.handle, CUBLAS_PEDANTIC_MATH) != CUBLAS_STATUS_SUCCESS) return 2;
    if(cudaMemcpy(s.docs, docs, db, cudaMemcpyHostToDevice) != cudaSuccess ||
       cudaMemcpy(s.centroids, cells, cb, cudaMemcpyHostToDevice) != cudaSuccess) return 3;
    const float one = 1, zero = 0;
    for(int start = 0; start < n; start += tile) {
        int count = n - start;
        if(count > tile) count = tile;
        if(cublasSgemm(s.handle, CUBLAS_OP_T, CUBLAS_OP_N, k, count, dimensions,
                       &one, s.centroids, dimensions, s.docs + start * dimensions,
                       dimensions, &zero, s.scores, k) != CUBLAS_STATUS_SUCCESS) return 4;
        best<<<count, block>>>(s.scores, k, s.ids + start);
        if(cudaGetLastError() != cudaSuccess) return 5;
    }
    return cudaMemcpy(out, s.ids, sizeof(int) * n, cudaMemcpyDeviceToHost) == cudaSuccess ? 0 : 6;
}
