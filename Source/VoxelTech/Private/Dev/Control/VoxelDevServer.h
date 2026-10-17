#pragma once

#include "CoreMinimal.h"
#include "HttpRouteHandle.h"

class IHttpRouter;
class UVoxelDevControlSubsystem;

/**
 * The dev control's web routes, on 127.0.0.1 only, for requests with the X-VoxelDev header (not web pages):
 * POST /jobs (body: action lines, one per line; # starts a comment) queues a job and answers its id,
 * GET /job?id=N its state and each ended line's outcome, GET /status, GET /actions, POST /cancel.
 */
class FVoxelDevServer
{
public:
	/** Listens on Port, or returns null when it is taken. */
	static TSharedPtr<FVoxelDevServer> Start(UVoxelDevControlSubsystem& Control, uint32 Port);
	~FVoxelDevServer();

private:
	FVoxelDevServer(UVoxelDevControlSubsystem& InControl, TSharedRef<IHttpRouter> InRouter, uint32 InPort);
	void Bind();

	UVoxelDevControlSubsystem& Control;
	TSharedRef<IHttpRouter> Router;
	uint32 Port = 0;
	TArray<FHttpRouteHandle> Routes;
};
