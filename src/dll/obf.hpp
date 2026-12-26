#pragma once

#include <cstddef>
#include <string>

// Compile-time XOR string obfuscation: the literal never appears in the binary
// in plaintext; decryption happens at first use.
namespace obf {
	template <std::size_t N, unsigned char K>
	struct Lit {
		char data[N]{};

		constexpr Lit(const char (&s)[N])
		{
			for (std::size_t i = 0; i < N; ++i)
				data[i] = static_cast<char>(static_cast<unsigned char>(s[i]) ^
					static_cast<unsigned char>(K + i * 17));
		}

		std::string decode() const
		{
			std::string out(N - 1, '\0');
			for (std::size_t i = 0; i + 1 < N; ++i)
				out[i] = static_cast<char>(static_cast<unsigned char>(data[i]) ^
					static_cast<unsigned char>(K + i * 17));
			return out;
		}
	};
}

#define OBF(s) ([]() { \
	static constexpr obf::Lit<sizeof(s), 0x5B> lit(s); \
	static const std::string v = lit.decode(); \
	return v; \
}())
