// 無効化: #define USE_TELLER_LITERALS false
#pragma once

#ifndef USE_TELLER_LITERALS
#define USE_TELLER_LITERALS true
#endif

// 定義は各単位のヘッダー
namespace Teller::literals {}

#if USE_TELLER_LITERALS
using namespace Teller::literals;
#endif
