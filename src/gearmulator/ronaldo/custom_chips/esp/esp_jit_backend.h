#pragma once

// The native side of Dispatcher: the host's code generator and the kernels' lifetime.
// Included by esp.cpp for the board sizes; a test that instantiates its own ERAM size
// includes it too.

#include "esp.h"
#include "esp_jit_arm64.h"
#include "esp_jit_x86.h"

#include <mutex>

namespace esp
{
#if CHIPS_JIT_ARM64
	template <int N> using JitBackend = JitArm64<N>;
#elif CHIPS_JIT_X86_64
	template <int N> using JitBackend = JitX86<N>;
#endif

#if CHIPS_JIT_ASMJIT
	// One code allocator for every ESP; asmjit's JitAllocator is thread safe.
	inline asmjit::JitRuntime& jitRuntime()
	{
		static asmjit::JitRuntime runtime;
		return runtime;
	}
#endif

	template <int lg2eramSize>
	struct Dispatcher<lg2eramSize>::NativeKernel
	{
		// structureGeneration belongs to one dispatcher. Compare the actual program before
		// sharing and keep the result's adoption key local to the requesting dispatcher.
		explicit NativeKernel(const CompileRequest& request) : key(request.key), program(request.program) {}

		bool matches(const CompileRequest& request) const
		{
			return key.clocks == request.key.clocks && key.configuration == request.key.configuration &&
				std::memcmp(program.words, request.program.words, sizeof(program.words)) == 0;
		}

		~NativeKernel()
		{
#if CHIPS_JIT_ASMJIT
			if (function)
				jitRuntime().release(function);
#endif
		}

		const CompileKey key;
		const ProgramSnapshot program;
		std::once_flag ready;
		KernelFn function = nullptr;
	};

	template <int lg2eramSize>
	typename Dispatcher<lg2eramSize>::CompiledPtr Dispatcher<lg2eramSize>::compile(const CompileRequest& request)
	{
		auto compiled = std::make_unique<Compiled>();
		compiled->key = request.key;
#if CHIPS_JIT_ASMJIT
		try
		{
			// Lookup and compilation run on the workers. Different programs compile in parallel.
			// Weak entries never keep executable code or program snapshots alive.
			static std::mutex mutex;
			static std::vector<std::weak_ptr<NativeKernel>> kernels;
			std::shared_ptr<NativeKernel> kernel;
			{
				std::lock_guard lock(mutex);
				std::erase_if(kernels, [](const auto& entry) { return entry.expired(); });
				for (const auto& entry : kernels)
				{
					auto existing = entry.lock();
					if (existing && existing->matches(request))
					{
						kernel = std::move(existing);
						break;
					}
				}
				if (!kernel)
				{
					// Separate the object from its control block so stale weak entries retain no snapshot.
					kernel = std::shared_ptr<NativeKernel>(new NativeKernel(request));
					kernels.emplace_back(kernel);
				}
			}
			bool generated = false;
			std::call_once(kernel->ready, [&] {
				generated = true;
				try
				{
					kernel->function = JitBackend<lg2eramSize>::compile(jitRuntime(), request.program, request.key.clocks);
				}
				catch (...)
				{
					// Complete the once flag even when the code-size guard throws.
					// MinGW's pthread_once can leave it blocked if an exception escapes.
					kernel->function = nullptr;
				}
			});
			compiled->kernel = kernel->function;
			compiled->reused = !generated;
			if (compiled->kernel)
				compiled->owner = std::move(kernel);
		}
		catch (...)
		{
			compiled->kernel = nullptr;
		}
#endif
		return compiled;
	}
}
