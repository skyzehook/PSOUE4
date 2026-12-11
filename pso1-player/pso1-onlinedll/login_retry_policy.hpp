#pragma once
namespace PsoLoginRetry {

template<class Status> inline bool CompletedNoResponse(Status status,int httpCode) {
    return (httpCode==0||httpCode==-1)&&(status==Status::Failed||status==Status::Failed_ConnectionError);
}
}
