#include "KikiRunDirectory.h"
#include "KikiDiagnosticIdentity.h"
#include <fstream>
#include <iostream>

int main()
{
	std::error_code error;
	const auto root = std::filesystem::temp_directory_path() /
		("kiki-run-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
	const auto first = Kiki::CreateRunDirectory(root, "GHOSTBUSTERS_LE/1.17.0", error);
	if (error || first.empty()) return 1;
	std::ofstream(first / "preserved.txt") << "abc";
#ifdef _WIN32
	if (Kiki::DiagnosticFileHash(first / "preserved.txt") !=
	    "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") return 1;
#endif
	const auto second = Kiki::CreateRunDirectory(root, "GHOSTBUSTERS_LE/1.17.0", error);
	const auto other = Kiki::CreateRunDirectory(root, "OTHER/1.0", error);
	const bool ok = !error && first != second && second.parent_path() != other.parent_path() &&
		first.parent_path().filename() == "GHOSTBUSTERS_LE_1.17.0" &&
		std::filesystem::exists(first / "preserved.txt");
	std::filesystem::remove_all(root, error);
	if (ok) std::cout << "Distinct sessions and profiles preserve previous logs\n";
	return ok ? 0 : 1;
}
