import sys, imp
class EmbeddedImporter(object):
    def find_module(self, fullname, path=None):
        return self if fullname in _embedded_sources else None
    def load_module(self, fullname):
        if fullname in sys.modules:
            return sys.modules[fullname]
        source, package = _embedded_sources[fullname]
        module = imp.new_module(fullname)
        module.__file__ = '<embedded>/' + fullname.replace('.', '/') + '.py'
        module.__loader__ = self
        module.__package__ = fullname if package else fullname.rpartition('.')[0]
        if package:
            module.__path__ = []
        sys.modules[fullname] = module
        try:
            exec compile(source, module.__file__, 'exec', 0, True) in module.__dict__
        except:
            del sys.modules[fullname]
            raise
        return module
sys.path[:] = []
sys.meta_path.insert(0, EmbeddedImporter())
import encodings
import nxscriptpp_runtime
