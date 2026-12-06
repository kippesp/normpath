#ifndef NP_APPLICATION_H
#define NP_APPLICATION_H

#include <span>

namespace np {

// Process preparation must succeed before calling the application.
int runApplication(std::span<char*> a_arguments) noexcept;

}  // namespace np

#endif  // NP_APPLICATION_H
