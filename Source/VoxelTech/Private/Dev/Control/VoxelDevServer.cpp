#include "Dev/Control/VoxelDevServer.h"

#include "Dev/Control/VoxelDevControlSubsystem.h"
#include "Dom/JsonObject.h"
#include "HttpPath.h"
#include "HttpServerModule.h"
#include "HttpServerResponse.h"
#include "IHttpRouter.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
	TUniquePtr<FHttpServerResponse> Json(const TSharedRef<FJsonObject>& Object, EHttpServerResponseCodes Code = EHttpServerResponseCodes::Ok)
	{
		FString Text;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
		FJsonSerializer::Serialize(Object, Writer);
		TUniquePtr<FHttpServerResponse> Response = FHttpServerResponse::Create(Text, TEXT("application/json"));
		Response->Code = Code;
		return Response;
	}

	TUniquePtr<FHttpServerResponse> Refuse(const FString& Error, EHttpServerResponseCodes Code = EHttpServerResponseCodes::BadRequest)
	{
		const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetStringField(TEXT("error"), Error);
		return Json(Object, Code);
	}

	/** The body's action lines: one per line, blank lines and # comments left out. */
	TArray<FString> ReadLines(const FHttpServerRequest& Request)
	{
		const FUTF8ToTCHAR Converted(reinterpret_cast<const ANSICHAR*>(Request.Body.GetData()), Request.Body.Num());
		const FString Body(Converted.Length(), Converted.Get());
		TArray<FString> Raw;
		Body.ParseIntoArrayLines(Raw);
		TArray<FString> Lines;
		for (const FString& Line : Raw)
		{
			const FString Trimmed = Line.TrimStartAndEnd();
			if (!Trimmed.IsEmpty() && !Trimmed.StartsWith(TEXT("#"))) { Lines.Add(Trimmed); }
		}
		return Lines;
	}

	/**
	 * Whether a request comes from an agent's script, not from a web page open on this computer: a page can post to
	 * 127.0.0.1 too, but a browser adds a header of its own only once the server agrees (it never does here), and a page
	 * whose site name was pointed at 127.0.0.1 still names that site as its host.
	 */
	bool IsFromAgent(const FHttpServerRequest& Request, uint32 Port)
	{
		if (!Request.Headers.Contains(TEXT("x-voxeldev"))) { return false; }
		const TArray<FString>* Host = Request.Headers.Find(TEXT("host"));
		const FString PortText = FString::Printf(TEXT(":%u"), Port);
		return Host && Host->Num() == 1 && ((*Host)[0] == TEXT("127.0.0.1") + PortText || (*Host)[0] == TEXT("localhost") + PortText);
	}

	const TCHAR* StateName(EVoxelDevJobState State)
	{
		switch (State)
		{
		case EVoxelDevJobState::Queued: return TEXT("queued");
		case EVoxelDevJobState::Running: return TEXT("running");
		case EVoxelDevJobState::Done: return TEXT("done");
		case EVoxelDevJobState::Failed: return TEXT("failed");
		default: return TEXT("cancelled");
		}
	}

	TSharedRef<FJsonObject> DescribeJob(const FVoxelDevJob& Job)
	{
		const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetNumberField(TEXT("id"), Job.Id);
		Object->SetStringField(TEXT("state"), StateName(Job.State));
		Object->SetNumberField(TEXT("lines"), Job.Lines.Num());
		TArray<TSharedPtr<FJsonValue>> Steps;
		for (const FVoxelDevStep& Step : Job.Steps)
		{
			const TSharedRef<FJsonObject> Each = MakeShared<FJsonObject>();
			Each->SetStringField(TEXT("line"), Step.Line);
			Each->SetBoolField(TEXT("ok"), Step.Outcome.bOk);
			Each->SetStringField(TEXT("text"), Step.Outcome.Text);
			Steps.Add(MakeShared<FJsonValueObject>(Each));
		}
		Object->SetArrayField(TEXT("steps"), Steps);
		return Object;
	}
}

TSharedPtr<FVoxelDevServer> FVoxelDevServer::Start(UVoxelDevControlSubsystem& Control, uint32 Port)
{
	FHttpServerModule& Http = FHttpServerModule::Get();
	Http.StartAllListeners();
	const TSharedPtr<IHttpRouter> Router = Http.GetHttpRouter(Port, /*bFailOnBindFailure*/ true);
	if (!Router) { return nullptr; }
	const TSharedRef<FVoxelDevServer> Server = MakeShareable(new FVoxelDevServer(Control, Router.ToSharedRef(), Port));
	Server->Bind();
	return Server;
}

FVoxelDevServer::FVoxelDevServer(UVoxelDevControlSubsystem& InControl, TSharedRef<IHttpRouter> InRouter, uint32 InPort)
	: Control(InControl), Router(MoveTemp(InRouter)), Port(InPort)
{
}

FVoxelDevServer::~FVoxelDevServer()
{
	for (const FHttpRouteHandle& Route : Routes) { Router->UnbindRoute(Route); }
}

void FVoxelDevServer::Bind()
{
	const auto Route = [this](const TCHAR* Path, EHttpServerRequestVerbs Verb, TFunction<TUniquePtr<FHttpServerResponse>(const FHttpServerRequest&)> Answer)
	{
		Routes.Add(Router->BindRoute(FHttpPath(Path), Verb, FHttpRequestHandler::CreateLambda(
			[this, Answer = MoveTemp(Answer)](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
			{
				if (!IsFromAgent(Request, Port))
				{
					OnComplete(Refuse(TEXT("send the X-VoxelDev header to 127.0.0.1 (Tools/game.ps1 does)"), EHttpServerResponseCodes::Forbidden));
					return true;
				}
				Control.NoteRequest();
				OnComplete(Answer(Request));
				return true;
			})));
	};

	Route(TEXT("/jobs"), EHttpServerRequestVerbs::VERB_POST, [this](const FHttpServerRequest& Request)
	{
		FString Error;
		const TOptional<int32> Id = Control.Queue(ReadLines(Request), Error);
		if (!Id) { return Refuse(Error); }
		return Json(DescribeJob(*Control.FindJob(*Id)));
	});
	Route(TEXT("/job"), EHttpServerRequestVerbs::VERB_GET, [this](const FHttpServerRequest& Request)
	{
		const FString* Id = Request.QueryParams.Find(TEXT("id"));
		const FVoxelDevJob* Job = Id && Id->IsNumeric() ? Control.FindJob(FCString::Atoi(**Id)) : nullptr;
		if (!Job) { return Refuse(TEXT("no such job (only the last 100 ended ones are kept)"), EHttpServerResponseCodes::NotFound); }
		return Json(DescribeJob(*Job));
	});
	Route(TEXT("/status"), EHttpServerRequestVerbs::VERB_GET, [this](const FHttpServerRequest&)
	{
		const FVoxelDevStatus Status = Control.GetStatus();
		const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetBoolField(TEXT("ready"), Status.bReady);
		// game.ps1 checks it is its own game before stopping it.
		Object->SetNumberField(TEXT("pid"), FPlatformProcess::GetCurrentProcessId());
		if (Status.Running) { Object->SetNumberField(TEXT("running"), *Status.Running); }
		Object->SetNumberField(TEXT("queued"), Status.Queued);
		return Json(Object);
	});
	Route(TEXT("/actions"), EHttpServerRequestVerbs::VERB_GET, [this](const FHttpServerRequest&)
	{
		return FHttpServerResponse::Create(Control.DescribeActions(), TEXT("text/plain"));
	});
	Route(TEXT("/cancel"), EHttpServerRequestVerbs::VERB_POST, [this](const FHttpServerRequest&)
	{
		Control.Cancel();
		const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetBoolField(TEXT("cancelled"), true);
		return Json(Object);
	});
}
