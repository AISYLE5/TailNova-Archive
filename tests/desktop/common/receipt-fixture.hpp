// SPDX-License-Identifier: BSD-3-Clause
#pragma once
#include "../../../desktop/common/files.hpp"
namespace tn {
static std::map<string,string> receipts;
string pendingReceipts(const string& id){return receipts[id];}
void saveReceipts(const string& id,const string& data){receipts[id]=data;}
}
