#ifndef MOCK_CORE_H
#define MOCK_CORE_H
#include "fenestra_services.h"
/* a plugin's own test may serve more names: q == 0 asks whether the name exists (FX_OK) */
FxResult mock_service(const char *name, uint64_t op, const FxServiceRequest *q, FxServiceReply *a);
void mock_tick(uint64_t ms);
extern unsigned mock_requests, mock_failures;
#endif
