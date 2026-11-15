#include "cpulp/compute_job.hpp"

namespace cpulp {

Status validate_job(const ComputeJob& job) noexcept {
    if(job.fn == nullptr || job.plan == nullptr){
        return Status{ErrorCode::kInvalidArgument, 0, "validate_job.null"};
    }

    Status result = validate_plan(*job.plan);

    if(!result.ok()){
        return Status{ErrorCode::kInvalidPlan, 0, "validate_job.plan"};
    }

    switch(job.kind){
        case JobKind::kFp32:
        case JobKind::kI8:
        case JobKind::kTestProbe:
        if(job.ctx == nullptr){
            return Status{ErrorCode::kInvalidArgument, 0, "validate_job.ctx"};
        }
        break;

        case JobKind::kEmpty:
            break;

        default:
            return Status{ErrorCode::kInvalidArgument, 0, "validate_job.kind"};
    }

    return Status{};
}

}  // namespace cpulp
