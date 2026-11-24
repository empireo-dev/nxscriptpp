#pragma once
#include <memory>
#include <string>
struct _object;
namespace nxscriptpp
{
// Native preprocessing for uncompyle6; never executes the inspected code.
class LiteralCompaction
{
  public:
    explicit LiteralCompaction(_object *code);
    ~LiteralCompaction();
    _object *get_code() const noexcept; // Borrowed; valid for this object's lifetime.
    bool get_changed() const noexcept;
    std::string restore(const std::string &source) const;

  private:
    struct State;
    std::unique_ptr<State> _state;
};
} // namespace nxscriptpp
