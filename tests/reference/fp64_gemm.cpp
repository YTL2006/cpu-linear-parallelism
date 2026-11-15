#include "fp64_gemm.hpp"

#include <cmath>
#include <limits>

namespace cpulp::reference {

Status fp64_gemm_reference(const ConstF32View& x, const ConstF32View& w, double* r, double* a, std::size_t ldr) noexcept {
	if(x.data == nullptr || w.data == nullptr || r == nullptr || a == nullptr){
		return Status{ErrorCode::kInvalidArgument, 0, "fp64_ref.null"};
	}

	if(x.rows == 0 || x.cols == 0 || w.rows == 0 || w.cols == 0 || x.cols != w.rows){
		return Status{ErrorCode::kInvalidShape, 0, "fp64_ref.shape"};
	}

	if(x.ld < x.cols || w.ld < w.cols || ldr < w.cols){
		return Status{ErrorCode::kInvalidStride, 0, "fp64_ref.stride"};
	}


	const std::size_t max_size = std::numeric_limits<std::size_t>::max();

	auto valid_input_extent = [max_size](
		std::size_t rows,
		std::size_t cols,
		std::size_t ld
	) noexcept -> bool {
		if(rows - 1 > (max_size - cols) / ld){
			return false;
		}

		std::size_t extent = (rows - 1)*ld + cols;

		return extent <= max_size / sizeof(float);
	};

	if(!valid_input_extent(x.rows, x.cols, x.ld) || !valid_input_extent(w.rows, w.cols, w.ld)){
		return Status{ErrorCode::kSizeOverflow, 0, "fp64_ref.input_extent"};
	}

    const std::size_t M = x.rows;
    const std::size_t K = x.cols;
    const std::size_t N = w.cols;

	if(M > max_size / ldr){
        return Status{ErrorCode::kSizeOverflow, 0, "fp64_ref.output_elements"};
    }

    std::size_t output_elements = M * ldr;

    if(output_elements > max_size / sizeof(double)){
        return Status{ErrorCode::kSizeOverflow, 0, "fp64_ref.output_bytes"};
    }

    for(std::size_t i = 0; i < M; i++){
        for(std::size_t j = 0; j < N; j++){
            double sum = 0.0;
            double abs_sum = 0.0;

            for(std::size_t k = 0; k < K; k++){
				double xv = static_cast<double>(x.data[i*x.ld+k]);
				double wv = static_cast<double>(w.data[k*w.ld+j]);
                double product = xv*wv;
				sum += product;
				abs_sum += std::abs(product);
            }

			r[i*ldr+j] = sum;
			a[i*ldr+j] = abs_sum;
        }
    }

    return Status{};	
}

}  // namespace cpulp::reference
