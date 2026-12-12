#ifndef HUSH_LOGGING_HPP
#define HUSH_LOGGING_HPP

#include <memory>

namespace hush
{

class logging_context
{
public:
    logging_context();
    ~logging_context();

    logging_context(const logging_context &)            = delete;
    logging_context &operator=(const logging_context &) = delete;

    logging_context(logging_context &&)            = delete;
    logging_context &operator=(logging_context &&) = delete;

private:
    struct implementation;
    std::unique_ptr<implementation> impl_;
};

} // namespace hush

#endif
